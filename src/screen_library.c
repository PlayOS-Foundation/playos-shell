/**
 * screen_library.c — Game library browser for PlayOS Shell
 *
 * Scans /data/games for installed titles, validates each game manifest,
 * renders a controller-navigable grid with selection highlighting, and
 * shows per-game icon art when assets/icon.png is present.
 *
 * SPDX-License-Identifier: MIT
 */

#include "shell.h"
#include "playos/playos.h"
#include "playos/playos_storage.h"
#include "playos/playos_logging.h"
#include "raylib.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <dirent.h>
#include <sys/stat.h>
#include <unistd.h>
#include <strings.h>

static void favorites_load(struct playos_shell *s);
static void playtime_scan(struct playos_shell *s);

/* ── Per-game icon textures (GPU side) ─────────────────────────────────── */
static Texture2D s_game_icons[64];
static bool     s_game_icons_loaded[64];

/* ── Minimal JSON string extractor ──────────────────────────────────────
 * Extracts a quoted string value for a given key from a simple JSON object.
 * Handles the constrained format used by PlayOS game manifests.
 * Returns the number of characters written to out (excluding null), or 0. */
static int
json_get_string(const char *json, const char *key,
                char *out, size_t out_sz)
{
    if (!json || !key || !out || out_sz == 0)
        return 0;

    /* Search for "key" */
    char search[256];
    snprintf(search, sizeof(search), "\"%s\"", key);

    const char *pos = strstr(json, search);
    if (!pos)
        return 0;

    /* Move past "key": */
    pos += strlen(search);
    while (*pos == ' ' || *pos == ':' || *pos == '\t' || *pos == '\n')
        pos++;

    if (*pos != '"')
        return 0;
    pos++; /* Skip opening quote */

    /* Copy until closing quote */
    size_t i = 0;
    while (*pos && *pos != '"' && i < out_sz - 1) {
        /* Handle simple escape sequences */
        if (*pos == '\\' && *(pos + 1)) {
            pos++;
            switch (*pos) {
            case '"':  out[i++] = '"';  break;
            case '\\': out[i++] = '\\'; break;
            case 'n':  out[i++] = '\n'; break;
            case 't':  out[i++] = '\t'; break;
            default:   out[i++] = *pos; break;
            }
        } else {
            out[i++] = *pos;
        }
        pos++;
    }
    out[i] = '\0';
    return (int)i;
}

/* Minimal JSON integer extractor for game manifests. Returns 1 on success. */
static int
json_get_int(const char *json, const char *key, int *out)
{
    if (!json || !key || !out)
        return 0;

    char search[256];
    snprintf(search, sizeof(search), "\"%s\"", key);

    const char *pos = strstr(json, search);
    if (!pos)
        return 0;

    pos += strlen(search);
    while (*pos == ' ' || *pos == ':' || *pos == '\t' || *pos == '\n')
        pos++;

    if (!(*pos == '-' || (*pos >= '0' && *pos <= '9')))
        return 0;

    char *end = NULL;
    long v = strtol(pos, &end, 10);
    if (end == pos)
        return 0;

    *out = (int)v;
    return 1;
}

/* Architecture of the host binary the shell was compiled for. */
static const char *
host_architecture(void)
{
#if defined(__x86_64__)
    return "x86_64";
#elif defined(__aarch64__)
    return "aarch64";
#else
    return "unknown";
#endif
}

/* Read entire file into a malloc'd buffer. Caller must free. */
static char *
read_file(const char *path)
{
    FILE *f = fopen(path, "r");
    if (!f)
        return NULL;

    fseek(f, 0, SEEK_END);
    long sz = ftell(f);
    if (sz <= 0 || sz > 65536) { /* 64KB sanity limit */
        fclose(f);
        return NULL;
    }
    rewind(f);

    char *buf = (char *)malloc((size_t)sz + 1);
    if (!buf) {
        fclose(f);
        return NULL;
    }

    size_t n = fread(buf, 1, (size_t)sz, f);
    fclose(f);
    buf[n] = '\0';
    return buf;
}

/* Validate a game directory's manifest against the current host and the
 * supported API version, then populate the shell game arrays at index.
 * Returns 1 when the game is valid and was loaded, 0 when it was skipped. */
static int
validate_and_load_manifest(struct playos_shell *s, int index,
                           const char *games_path, const char *dir_name)
{
    char manifest_path[640];
    snprintf(manifest_path, sizeof(manifest_path),
             "%s/%s/manifest.json", games_path, dir_name);

    char *json = read_file(manifest_path);
    if (!json) {
        PLAYOS_LOG_W("shell", "library: skip %s (cannot read manifest)",
                     dir_name);
        return 0;
    }

    char id[256]         = {0};
    char name[256]       = {0};
    char version[256]    = {0};
    char executable[256] = {0};
    char architecture[64] = {0};
    int  api_version     = 0;

    int ok = 1;
    if (json_get_string(json, "id", id, sizeof(id)) <= 0) {
        PLAYOS_LOG_W("shell", "library: skip %s (missing id)", dir_name);
        ok = 0;
    }
    if (json_get_string(json, "name", name, sizeof(name)) <= 0) {
        PLAYOS_LOG_W("shell", "library: skip %s (missing name)", dir_name);
        ok = 0;
    }
    if (json_get_string(json, "version", version, sizeof(version)) <= 0) {
        PLAYOS_LOG_W("shell", "library: skip %s (missing version)", dir_name);
        ok = 0;
    }
    if (json_get_string(json, "executable", executable, sizeof(executable)) <= 0) {
        PLAYOS_LOG_W("shell", "library: skip %s (missing executable)", dir_name);
        ok = 0;
    }
    if (json_get_string(json, "architecture", architecture,
                        sizeof(architecture)) <= 0) {
        PLAYOS_LOG_W("shell", "library: skip %s (missing architecture)", dir_name);
        ok = 0;
    }
    if (!json_get_int(json, "api_version", &api_version)) {
        PLAYOS_LOG_W("shell", "library: skip %s (missing api_version)", dir_name);
        ok = 0;
    }

    if (!ok) {
        free(json);
        return 0;
    }

    /* The manifest id must match the directory name. */
    if (strcmp(id, dir_name) != 0) {
        PLAYOS_LOG_W("shell", "library: skip %s (id mismatch: %s)",
                     dir_name, id);
        free(json);
        return 0;
    }

    /* api_version must be supported by this shell build. */
    if (api_version < 1 || api_version > PLAYOS_API_VERSION) {
        PLAYOS_LOG_W("shell", "library: skip %s (unsupported api_version %d)",
                     dir_name, api_version);
        free(json);
        return 0;
    }

    /* Architecture must match the running host. */
    if (strcmp(architecture, host_architecture()) != 0) {
        PLAYOS_LOG_W("shell", "library: skip %s (architecture %s != %s)",
                     dir_name, architecture, host_architecture());
        free(json);
        return 0;
    }

    /* The referenced executable must exist inside the game directory. */
    char exe_path[640];
    snprintf(exe_path, sizeof(exe_path), "%s/%s/%s",
             games_path, dir_name, executable);
    if (access(exe_path, F_OK) != 0) {
        PLAYOS_LOG_W("shell", "library: skip %s (executable missing: %s)",
                     dir_name, executable);
        free(json);
        return 0;
    }

    /* Valid — populate the shell arrays. */
    strncpy(s->game_ids[index], id, sizeof(s->game_ids[0]) - 1);
    s->game_ids[index][sizeof(s->game_ids[0]) - 1] = '\0';

    strncpy(s->game_names[index], name, sizeof(s->game_names[0]) - 1);
    s->game_names[index][sizeof(s->game_names[0]) - 1] = '\0';

    strncpy(s->game_versions[index], version, sizeof(s->game_versions[0]) - 1);
    s->game_versions[index][sizeof(s->game_versions[0]) - 1] = '\0';

    char description[256] = {0};
    json_get_string(json, "description", description, sizeof(description));
    strncpy(s->game_descriptions[index], description,
            sizeof(s->game_descriptions[0]) - 1);
    s->game_descriptions[index][sizeof(s->game_descriptions[0]) - 1] = '\0';

    char icon_path[640];
    snprintf(icon_path, sizeof(icon_path), "%s/%s/assets/icon.png",
             games_path, dir_name);
    s->game_has_icon[index] = (access(icon_path, F_OK) == 0);

    free(json);
    return 1;
}

/* Swap two game entries (all text fields and the icon flag). */
static void
swap_games(struct playos_shell *s, int a, int b)
{
    char buf128[128];
    char buf64[64];
    char buf256[256];

    memcpy(buf128, s->game_ids[a], sizeof(buf128));
    memcpy(s->game_ids[a], s->game_ids[b], sizeof(buf128));
    memcpy(s->game_ids[b], buf128, sizeof(buf128));

    memcpy(buf128, s->game_names[a], sizeof(buf128));
    memcpy(s->game_names[a], s->game_names[b], sizeof(buf128));
    memcpy(s->game_names[b], buf128, sizeof(buf128));

    memcpy(buf64, s->game_versions[a], sizeof(buf64));
    memcpy(s->game_versions[a], s->game_versions[b], sizeof(buf64));
    memcpy(s->game_versions[b], buf64, sizeof(buf64));

    memcpy(buf256, s->game_descriptions[a], sizeof(buf256));
    memcpy(s->game_descriptions[a], s->game_descriptions[b], sizeof(buf256));
    memcpy(s->game_descriptions[b], buf256, sizeof(buf256));

    bool has_icon = s->game_has_icon[a];
    s->game_has_icon[a] = s->game_has_icon[b];
    s->game_has_icon[b] = has_icon;
}

/* Stable insertion sort by display name (case-sensitive). */
static void
sort_games(struct playos_shell *s)
{
    for (int i = 1; i < s->game_count; i++) {
        for (int j = i; j > 0; j--) {
            if (strcasecmp(s->game_names[j - 1], s->game_names[j]) > 0)
                swap_games(s, j - 1, j);
            else
                break;
        }
    }
}

static void
library_unload_icons(void)
{
    for (int i = 0; i < 64; i++) {
        if (s_game_icons_loaded[i]) {
            UnloadTexture(s_game_icons[i]);
            s_game_icons_loaded[i] = false;
        }
    }
}

static void
library_load_icons(struct playos_shell *s, const char *games_path)
{
    library_unload_icons();

    for (int i = 0; i < s->game_count; i++) {
        s_game_icons_loaded[i] = false;
        if (!s->game_has_icon[i])
            continue;

        char icon_path[640];
        snprintf(icon_path, sizeof(icon_path),
                 "%s/%s/assets/icon.png", games_path, s->game_ids[i]);

        Texture2D tex = LoadTexture(icon_path);
        if (tex.id != 0) {
            s_game_icons[i] = tex;
            s_game_icons_loaded[i] = true;
        } else {
            PLAYOS_LOG_W("shell", "library: failed to load icon %s", icon_path);
            s->game_has_icon[i] = false;
        }
    }
}

/* ── Grid layout ──────────────────────────────────────────────────────── */

#define GRID_COLS       5
#define GRID_ROWS       2
#define SLOTS_PER_PAGE  (GRID_COLS * GRID_ROWS)

/* Card geometry is derived from the output surface at draw time rather than
 * hardcoded pixels, so the grid stays usable on both the 1080p host and the
 * ROG Ally's 7" panel (dpi_scale == 2.0). The 5x2 grid holds ~1" square cards
 * (target ~300px at 1080p) and paginates when more games are installed. */
#define GRID_SIDE_MARGIN_FRAC  0.06f
#define GRID_TOP_FRAC          0.15f
#define GRID_BOTTOM_FRAC       0.18f
#define GRID_GAP_X_FRAC        0.02f
#define GRID_GAP_Y_FRAC        0.015f

/* ── Enter: scan games directory ──────────────────────────────────────── */

void
screen_library_load(struct playos_shell *s, bool force)
{
    if (!force && s->library_scanned)
        return;

    s->library_scanned = true;
    s->game_count = 0;
    s->selected_game_index = 0;

    /* Clear manifest data arrays */
    memset(s->game_ids, 0, sizeof(s->game_ids));
    memset(s->game_names, 0, sizeof(s->game_names));
    memset(s->game_versions, 0, sizeof(s->game_versions));
    memset(s->game_descriptions, 0, sizeof(s->game_descriptions));
    memset(s->game_has_icon, 0, sizeof(s->game_has_icon));

    library_unload_icons();

    const char *games_path = playos_storage_get_games_path();
    if (!games_path) {
        PLAYOS_LOG_W("shell", "library: get_games_path() returned NULL");
        return;
    }

    DIR *dir = opendir(games_path);
    if (!dir) {
        PLAYOS_LOG_W("shell", "library: cannot open %s", games_path);
        return;
    }

    struct dirent *entry;
    while ((entry = readdir(dir)) != NULL) {
        /* Skip dotfiles */
        if (entry->d_name[0] == '.')
            continue;

        /* Only count directories */
        char full_path[512];
        snprintf(full_path, sizeof(full_path), "%s/%s", games_path,
                 entry->d_name);

        struct stat st;
        if (stat(full_path, &st) != 0 || !S_ISDIR(st.st_mode))
            continue;

        if (s->game_count >= 64) {
            PLAYOS_LOG_W("shell", "library: game limit reached; ignoring %s",
                         entry->d_name);
            continue;
        }

        /* Only a validated manifest advances the count. */
        if (validate_and_load_manifest(s, s->game_count, games_path,
                                       entry->d_name))
            s->game_count++;
    }

    closedir(dir);

    sort_games(s);
    library_load_icons(s, games_path);

    favorites_load(s);
    playtime_scan(s);
    s->library.filter[0] = '\0';
    s->library_filter_on = 0;
    library_view_rebuild(s);

    PLAYOS_LOG_I("shell", "library: found %d games in %s",
                 s->game_count, games_path);
}

/* ── Media Bar icon access (Sprint 28) ────────────────────────────────── */

bool
screen_library_draw_icon(struct playos_shell *s, int index,
                         float x, float y, float size, float alpha)
{
    if (index < 0 || index >= s->game_count)
        return false;
    if (!s->game_has_icon[index] || !s_game_icons_loaded[index])
        return false;

    Texture2D tex = s_game_icons[index];

    if (tex.id == 0 || tex.width <= 0 || tex.height <= 0)
        return false;

    if (alpha < 0.0f) alpha = 0.0f;
    if (alpha > 1.0f) alpha = 1.0f;

    Rectangle src = { 0.0f, 0.0f, (float)tex.width, (float)tex.height };
    Rectangle dst = { x, y, size, size };
    Color tint = { 255, 255, 255, (unsigned char)(alpha * 255.0f) };

    DrawTexturePro(tex, src, dst, (Vector2){ 0.0f, 0.0f }, 0.0f, tint);
    return true;
}

/* Recursive size of /data/games/<id> (Sprint 33). Bounded to 4096 entries and
 * 16 levels; symlinks are skipped. Returns -1 when the directory is absent. */
static long
game_dir_size_walk(const char *path, int depth, int *budget)
{
    if (depth > 16 || *budget <= 0)
        return 0;

    DIR *dir = opendir(path);
    if (!dir)
        return 0;

    long total = 0;
    struct dirent *e;
    while ((e = readdir(dir)) != NULL) {
        if (e->d_name[0] == '.')
            continue;
        if (--(*budget) <= 0)
            break;

        char child[640];
        if (snprintf(child, sizeof(child), "%s/%s", path, e->d_name) >=
            (int)sizeof(child))
            continue;

        struct stat st;
        if (lstat(child, &st) != 0)
            continue;
        if (S_ISLNK(st.st_mode))
            continue;
        if (S_ISDIR(st.st_mode))
            total += game_dir_size_walk(child, depth + 1, budget);
        else if (S_ISREG(st.st_mode))
            total += (long)st.st_size;
    }
    closedir(dir);
    return total;
}

long
screen_library_game_size(const char *id)
{
    const char *games_path = playos_storage_get_games_path();
    if (!games_path || !id || !id[0])
        return -1;

    char path[640];
    snprintf(path, sizeof(path), "%s/%s", games_path, id);

    struct stat st;
    if (stat(path, &st) != 0 || !S_ISDIR(st.st_mode))
        return -1;

    int budget = 4096;
    return game_dir_size_walk(path, 0, &budget);
}

/* ── S35: favourites, playtime scan, grouped view, search ──────────────── */

#define FAVORITES_PATH "/data/config/favorites"

int
library_is_favorite(const struct playos_shell *s, int game_index)
{
    if (!s || game_index < 0 || game_index >= s->game_count)
        return 0;
    for (int i = 0; i < s->favorite_count; i++) {
        if (strcmp(s->favorite_ids[i], s->game_ids[game_index]) == 0)
            return 1;
    }
    return 0;
}

static void
favorites_load(struct playos_shell *s)
{
    s->favorite_count = 0;

    FILE *f = fopen(FAVORITES_PATH, "r");
    if (!f)
        return;

    char line[160];
    while (fgets(line, sizeof(line), f) &&
           s->favorite_count < LIBRARY_MAX_FAVORITES) {
        line[strcspn(line, "\r\n")] = '\0';
        if (!library_id_valid(line))
            continue;
        if (library_id_in_favorites(line,
                                    (const char *const *)s->favorite_ids,
                                    s->favorite_count))
            continue;
        snprintf(s->favorite_ids[s->favorite_count],
                 sizeof(s->favorite_ids[0]), "%s", line);
        s->favorite_count++;
    }
    fclose(f);
}

static void
favorites_save(struct playos_shell *s)
{
    mkdir("/data/config", 0755);

    char tmp[64];
    snprintf(tmp, sizeof(tmp), "%s.tmp", FAVORITES_PATH);
    FILE *f = fopen(tmp, "w");
    if (!f) {
        PLAYOS_LOG_W("shell", "library: cannot write favorites");
        return;
    }
    for (int i = 0; i < s->favorite_count; i++)
        fprintf(f, "%s\n", s->favorite_ids[i]);
    if (fclose(f) != 0 || rename(tmp, FAVORITES_PATH) != 0)
        PLAYOS_LOG_W("shell", "library: favorites save failed");
}

static void
playtime_scan(struct playos_shell *s)
{
    for (int i = 0; i < s->game_count; i++) {
        long total = 0, last = 0;
        shell_playtime_get(s->game_ids[i], &total, &last);
        s->game_last_epochs[i] = last;
    }
}

void
library_view_rebuild(struct playos_shell *s)
{
    const char *ids[LIBRARY_MAX_GAMES];
    const char *names[LIBRARY_MAX_GAMES];
    const char *favs[LIBRARY_MAX_FAVORITES];
    struct library_view_input in;
    int focus_game = s->selected_game_index;
    char focus_id[128] = {0};

    if (focus_game >= 0 && focus_game < s->game_count)
        snprintf(focus_id, sizeof(focus_id), "%s", s->game_ids[focus_game]);

    for (int i = 0; i < s->game_count; i++) {
        ids[i] = s->game_ids[i];
        names[i] = s->game_names[i];
    }
    for (int i = 0; i < s->favorite_count; i++)
        favs[i] = s->favorite_ids[i];

    memset(&in, 0, sizeof(in));
    in.count = s->game_count;
    in.ids = ids;
    in.names = names;
    in.last_epochs = s->game_last_epochs;
    in.favorite_count = s->favorite_count;
    in.favorite_ids = favs;

    library_view_build(&s->library, &in);

    int row = -1;
    if (focus_id[0]) {
        for (int i = 0; i < s->game_count; i++) {
            if (strcmp(s->game_ids[i], focus_id) == 0) {
                row = library_view_row_for_game(&s->library, i);
                break;
            }
        }
    }
    if (row < 0)
        row = library_view_first_game_row(&s->library);
    if (row < 0 && s->library.count > 0)
        row = 0;
    s->media_bar.item = row >= 0 ? row : 0;
}

void
library_search_start(struct playos_shell *s)
{
    PlayOSTextRequest req;

    if (s->library_search_inflight)
        return;

    req.prompt = "Search games";
    req.max_len = LIBRARY_MAX_FILTER;
    req.masked = 0;

    if (playos_input_request_text(&req) == 0)
        s->library_search_inflight = 1;
    else
        shell_toast_push(s, "Search unavailable", 3.0);
}

int
library_search_active(const struct playos_shell *s)
{
    return s->library_search_inflight;
}

void
library_search_poll(struct playos_shell *s)
{
    PlayOSTextEvent ev;

    while (playos_input_poll_text(&ev)) {
        if (ev.type == PLAYOS_TEXT_EVENT_CHANGED ||
            ev.type == PLAYOS_TEXT_EVENT_COMMITTED) {
            snprintf(s->library.filter, sizeof(s->library.filter),
                     "%.*s", LIBRARY_MAX_FILTER, ev.text);
            s->library_filter_on = (s->library.filter[0] != '\0');
            library_view_rebuild(s);
        }
        if (ev.type != PLAYOS_TEXT_EVENT_CHANGED)
            s->library_search_inflight = 0;
    }
}

void
library_search_clear(struct playos_shell *s)
{
    s->library.filter[0] = '\0';
    s->library_filter_on = 0;
    library_view_rebuild(s);
}

void
library_favorite_toggle(struct playos_shell *s, int game_index)
{
    if (!s || game_index < 0 || game_index >= s->game_count)
        return;

    const char *id = s->game_ids[game_index];
    int found = -1;
    for (int i = 0; i < s->favorite_count; i++) {
        if (strcmp(s->favorite_ids[i], id) == 0) {
            found = i;
            break;
        }
    }

    if (found >= 0) {
        for (int i = found; i + 1 < s->favorite_count; i++)
            memmove(s->favorite_ids[i], s->favorite_ids[i + 1],
                    sizeof(s->favorite_ids[0]));
        s->favorite_count--;
        shell_toast_push(s, "Removed from Favorites", 3.0);
    } else if (s->favorite_count < LIBRARY_MAX_FAVORITES) {
        char copy[128];
        snprintf(copy, sizeof(copy), "%s", id);
        snprintf(s->favorite_ids[s->favorite_count],
                 sizeof(s->favorite_ids[0]), "%s", copy);
        s->favorite_count++;
        shell_toast_push(s, "Added to Favorites", 3.0);
    }

    favorites_save(s);
    library_view_rebuild(s);
}
