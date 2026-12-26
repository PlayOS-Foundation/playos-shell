/**
 * cloud_models.c — pure PlayOSUniverse cloud UI models (Sprint 113)
 *
 * SPDX-License-Identifier: MIT
 */

#include "cloud_models.h"
#include "json_util.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void copy_str(char *dst, size_t sz, const char *src)
{
    if (!dst || sz == 0) return;
    if (!src) { dst[0] = '\0'; return; }
    size_t i = 0;
    while (i + 1 < sz && src[i]) {
        dst[i] = src[i];
        i++;
    }
    dst[i] = '\0';
}

/* Find the value of a top-level/object key (first occurrence). */
static const char *find_value(const char *json, const char *key)
{
    if (!json || !key) return NULL;
    char pat[128];
    snprintf(pat, sizeof(pat), "\"%s\"", key);
    const char *p = strstr(json, pat);
    if (!p) return NULL;
    p += strlen(pat);
    while (*p == ' ' || *p == '\t' || *p == '\n' || *p == '\r') p++;
    if (*p != ':') return NULL;
    p++;
    while (*p == ' ' || *p == '\t' || *p == '\n' || *p == '\r') p++;
    return p;
}

static int get_string(const char *json, const char *key, char *out, size_t sz)
{
    return json_util_get_string(json, key, out, sz);
}
static int get_int(const char *json, const char *key, int *out)
{
    return json_util_get_int(json, key, out);
}
static int get_bool(const char *json, const char *key, int *out)
{
    return json_util_get_bool(json, key, out);
}
static int get_num(const char *json, const char *key, double *out)
{
    const char *v = find_value(json, key);
    if (!v) return 0;
    char *end = NULL;
    double d = strtod(v, &end);
    if (end == v) return 0;
    *out = d;
    return 1;
}

int cloud_parse_manifest(const char *json, struct cloud_manifest *out)
{
    if (!out) return 0;
    memset(out, 0, sizeof(*out));
    if (!json) return 0;

    for (int i = 0; i < CLOUD_MAX_BOARDS; i++) {
        char obj[2048];
        if (!json_util_get_array_object(json, "leaderboards", i, obj, sizeof(obj)))
            break;
        struct cloud_board_def *b = &out->boards[out->nboards];
        if (!get_string(obj, "id", b->id, sizeof(b->id)) || !b->id[0])
            continue;
        if (!get_string(obj, "name", b->name, sizeof(b->name)) || !b->name[0])
            copy_str(b->name, sizeof(b->name), b->id);
        (void)get_string(obj, "description", b->description, sizeof(b->description));
        (void)get_string(obj, "score_type", b->score_type, sizeof(b->score_type));
        (void)get_string(obj, "order", b->order, sizeof(b->order));
        (void)get_string(obj, "unit", b->unit, sizeof(b->unit));
        b->lower = strcmp(b->order, "lower") == 0;
        b->has_min = get_num(obj, "min", &b->min_value);
        b->has_max = get_num(obj, "max", &b->max_value);
        out->nboards++;
    }
    for (int i = 0; i < CLOUD_MAX_ACHIEVEMENTS; i++) {
        char obj[2048];
        if (!json_util_get_array_object(json, "achievements", i, obj, sizeof(obj)))
            break;
        struct cloud_ach_def *a = &out->achievements[out->nach];
        if (!get_string(obj, "id", a->id, sizeof(a->id)) || !a->id[0])
            continue;
        if (!get_string(obj, "name", a->name, sizeof(a->name)) || !a->name[0])
            copy_str(a->name, sizeof(a->name), a->id);
        (void)get_string(obj, "description", a->description, sizeof(a->description));
        (void)get_bool(obj, "hidden", &a->hidden);
        (void)get_int(obj, "points", &a->points);
        a->target = 0;
        (void)get_num(obj, "target", &a->target);
        out->nach++;
    }
    return 1;
}

static int local_board_find(struct cloud_local_board *out, int n, const char *id)
{
    for (int i = 0; i < n; i++)
        if (strcmp(out[i].id, id) == 0) return i;
    return -1;
}

int cloud_parse_local_boards(const char *json, struct cloud_local_board *out,
                             int max)
{
    int n = 0;
    if (!json || !out || max <= 0) return 0;
    const char *p = strstr(json, "\"boards\"");
    if (!p) return 0;
    p = strchr(p, '{');
    if (!p) return 0;
    p++;
    while (*p && n < max) {
        while (*p == ' ' || *p == '\t' || *p == '\n' || *p == '\r' || *p == ',') p++;
        if (*p != '"') break;
        p++;
        char id[65];
        size_t k = 0;
        while (*p && *p != '"' && k + 1 < sizeof(id)) id[k++] = *p++;
        id[k] = '\0';
        if (*p != '"') break;
        p++;
        while (*p == ' ' || *p == ':') p++;
        if (*p != '{') break;
        p++;
        struct cloud_local_board b;
        memset(&b, 0, sizeof(b));
        copy_str(b.id, sizeof(b.id), id);
        int depth = 1;
        while (*p && depth > 0) {
            if (*p == '{') { depth++; p++; continue; }
            if (*p == '}') { depth--; p++; continue; }
            if (*p == '"' && depth == 1) {
                p++;
                char key[32];
                size_t j = 0;
                while (*p && *p != '"' && j + 1 < sizeof(key)) key[j++] = *p++;
                key[j] = '\0';
                if (*p == '"') p++;
                while (*p == ' ' || *p == ':') p++;
                if (strcmp(key, "local_best") == 0) {
                    char *end = NULL;
                    b.best = strtod(p, &end);
                    if (end != p) { b.has_best = 1; p = end; }
                    else { while (*p && *p != ',' && *p != '}') p++; }
                } else if (strcmp(key, "pending") == 0) {
                    b.pending = strncmp(p, "true", 4) == 0;
                    while (*p && *p != ',' && *p != '}') p++;
                } else {
                    while (*p && *p != ',' && *p != '}') p++;
                }
            } else {
                p++;
            }
        }
        int idx = local_board_find(out, n, id);
        if (idx < 0 && n < max) out[n++] = b;
        else if (idx >= 0) out[idx] = b;
    }
    return n;
}

static int local_ach_has(char arr[][65], int n, const char *id)
{
    for (int i = 0; i < n; i++)
        if (strcmp(arr[i], id) == 0) return 1;
    return 0;
}

int cloud_parse_local_achievements(const char *json, struct cloud_local_ach *out)
{
    if (!out) return 0;
    memset(out, 0, sizeof(*out));
    if (!json) return 0;
    for (int i = 0; i < CLOUD_MAX_ACHIEVEMENTS; i++) {
        char id[65];
        if (!json_util_get_array_string(json, "unlocks", i, id, sizeof(id)))
            break;
        if (id[0] && !local_ach_has(out->unlocks, out->nunlocks, id))
            copy_str(out->unlocks[out->nunlocks++], 65, id);
    }
    const char *p = strstr(json, "\"progress\"");
    if (p) {
        p = strchr(p, '{');
        if (p) {
            p++;
            while (*p && out->nprogress < CLOUD_MAX_ACHIEVEMENTS) {
                while (*p == ' ' || *p == '\t' || *p == '\n' || *p == '\r' || *p == ',') p++;
                if (*p != '"') break;
                p++;
                char id[65];
                size_t k = 0;
                while (*p && *p != '"' && k + 1 < sizeof(id)) id[k++] = *p++;
                id[k] = '\0';
                if (*p != '"') break;
                p++;
                while (*p == ' ' || *p == ':') p++;
                char *end = NULL;
                double v = strtod(p, &end);
                if (end == p) break;
                p = end;
                if (id[0] && !local_ach_has(out->progress_ids, out->nprogress, id)) {
                    copy_str(out->progress_ids[out->nprogress], 65, id);
                    out->progress_vals[out->nprogress++] = v;
                }
            }
        }
    }
    return 1;
}

void cloud_build_trophies(const struct cloud_manifest *man,
                          const struct cloud_local_ach *local,
                          struct cloud_trophy_model *out)
{
    if (!out) return;
    memset(out, 0, sizeof(*out));
    if (!man) return;
    for (int i = 0; i < man->nach; i++) {
        const struct cloud_ach_def *d = &man->achievements[i];
        struct cloud_ach_item *it = &out->items[out->count++];
        it->def = *d;
        it->unlocked = 0;
        it->progress = 0;
        out->points_total += d->points;
        if (local) {
            if (local_ach_has((char (*)[65])local->unlocks, local->nunlocks, d->id))
                it->unlocked = 1;
            for (int j = 0; j < local->nprogress; j++) {
                if (strcmp(local->progress_ids[j], d->id) == 0)
                    it->progress = local->progress_vals[j];
            }
        }
        if (it->unlocked) {
            out->unlocked_count++;
            out->points_earned += d->points;
            if (d->target > 0 && it->progress < d->target)
                it->progress = d->target;
        }
    }
}

int cloud_find_board(const struct cloud_manifest *man, const char *id)
{
    if (!man || !id) return -1;
    for (int i = 0; i < man->nboards; i++)
        if (strcmp(man->boards[i].id, id) == 0) return i;
    return -1;
}

const struct cloud_ach_item *cloud_find_trophy(const struct cloud_trophy_model *m,
                                               const char *id)
{
    if (!m || !id) return NULL;
    for (int i = 0; i < m->count; i++)
        if (strcmp(m->items[i].def.id, id) == 0) return &m->items[i];
    return NULL;
}

int cloud_new_unlocks(const struct cloud_trophy_model *m,
                      const char seen[][96], int seen_count,
                      char out[][96], int max)
{
    int n = 0;
    if (!m || !out || max <= 0) return 0;
    for (int i = 0; i < m->count && n < max; i++) {
        if (!m->items[i].unlocked) continue;
        int known = 0;
        for (int j = 0; j < seen_count; j++)
            if (strcmp(seen[j], m->items[i].def.id) == 0) { known = 1; break; }
        if (!known)
            snprintf(out[n++], 96, "%s", m->items[i].def.id);
    }
    return n;
}

void cloud_summary(const struct cloud_manifest *man,
                   const struct cloud_local_ach *ach,
                   const struct cloud_local_board *boards, int nboards,
                   struct cloud_game_summary *out)
{
    if (!out) return;
    memset(out, 0, sizeof(*out));
    if (!man) return;
    out->total = man->nach;
    out->boards = man->nboards;
    if (ach) {
        for (int i = 0; i < man->nach; i++) {
            if (local_ach_has((char (*)[65])ach->unlocks, ach->nunlocks,
                              man->achievements[i].id)) {
                out->unlocked++;
                out->points += man->achievements[i].points;
            }
        }
    }
    if (man->nboards > 0 && boards && nboards > 0) {
        const struct cloud_board_def *b = &man->boards[0];
        for (int i = 0; i < nboards; i++) {
            if (strcmp(boards[i].id, b->id) == 0 && boards[i].has_best) {
                out->has_best = 1;
                out->best = boards[i].best;
                break;
            }
        }
    }
}

double cloud_progress_fraction(const struct cloud_ach_item *item)
{
    if (!item) return 0.0;
    if (item->unlocked) return 1.0;
    if (item->def.target <= 0.0) return 0.0;
    double f = item->progress / item->def.target;
    if (f < 0.0) f = 0.0;
    if (f > 1.0) f = 1.0;
    return f;
}

void cloud_mask_text(const struct cloud_ach_item *item,
                     char *name, size_t name_sz,
                     char *desc, size_t desc_sz)
{
    if (!item) {
        copy_str(name, name_sz, "");
        copy_str(desc, desc_sz, "");
        return;
    }
    if (item->def.hidden && !item->unlocked) {
        copy_str(name, name_sz, "Hidden trophy");
        copy_str(desc, desc_sz, "Unlock to reveal");
        return;
    }
    copy_str(name, name_sz, item->def.name);
    copy_str(desc, desc_sz, item->def.description);
}

void cloud_format_score(double score, const struct cloud_board_def *def,
                        char *out, size_t out_sz)
{
    if (!out || out_sz == 0) return;
    const char *unit = def ? def->unit : "";
    if (def && strcmp(def->score_type, "duration_ms") == 0) {
        long ms = (long)(score + 0.5);
        if (ms < 0) ms = 0;
        long sec = ms / 1000;
        long rem = ms % 1000;
        if (rem > 0)
            snprintf(out, out_sz, "%ld:%02ld.%03ld", sec / 60, sec % 60, rem);
        else
            snprintf(out, out_sz, "%ld:%02ld", sec / 60, sec % 60);
        return;
    }
    if (def && strcmp(def->score_type, "decimal") == 0) {
        if (unit && unit[0]) snprintf(out, out_sz, "%.1f %s", score, unit);
        else snprintf(out, out_sz, "%.1f", score);
        return;
    }
    if (score < 1e15 && score == (double)(long long)score) {
        if (unit && unit[0]) snprintf(out, out_sz, "%lld %s", (long long)score, unit);
        else snprintf(out, out_sz, "%lld", (long long)score);
    } else {
        if (unit && unit[0]) snprintf(out, out_sz, "%.1f %s", score, unit);
        else snprintf(out, out_sz, "%.1f", score);
    }
}

void cloud_player_label(const char *display_name, const char *account_id,
                        char *out, size_t out_sz)
{
    if (!out || out_sz == 0) return;
    if (display_name && display_name[0]) {
        snprintf(out, out_sz, "%.48s", display_name);
        return;
    }
    if (account_id && account_id[0]) {
        char shortid[9];
        size_t n = strlen(account_id);
        if (n > 8) {
            memcpy(shortid, account_id, 8);
            shortid[8] = '\0';
        } else {
            copy_str(shortid, sizeof(shortid), account_id);
        }
        snprintf(out, out_sz, "Player %s", shortid);
        return;
    }
    snprintf(out, out_sz, "Player");
}

void cloud_status_label(int linked, int offline, int refreshing, int error,
                        char *out, size_t out_sz)
{
    if (!out || out_sz == 0) return;
    if (error) snprintf(out, out_sz, "Offline - showing local data");
    else if (!linked) snprintf(out, out_sz, "Link account to sync");
    else if (refreshing) snprintf(out, out_sz, "Refreshing...");
    else if (offline) snprintf(out, out_sz, "Offline - showing cached data");
    else snprintf(out, out_sz, "Online");
}

int cloud_parse_achievement_list(const char *json, struct cloud_trophy_model *model)
{
    if (!json || !model) return 0;
    int updated = 0;
    for (int i = 0; i < CLOUD_MAX_ACHIEVEMENTS; i++) {
        char obj[2048];
        if (!json_util_get_array_object(json, "achievements", i, obj, sizeof(obj)))
            break;
        char id[65];
        if (!get_string(obj, "id", id, sizeof(id)) || !id[0]) continue;
        int unlocked = 0, points = 0, hidden = 0;
        double progress = 0.0, target = 0.0;
        (void)get_bool(obj, "unlocked", &unlocked);
        (void)get_int(obj, "points", &points);
        (void)get_bool(obj, "hidden", &hidden);
        (void)get_num(obj, "progress", &progress);
        (void)get_num(obj, "target", &target);
        struct cloud_ach_item *it = NULL;
        for (int j = 0; j < model->count; j++)
            if (strcmp(model->items[j].def.id, id) == 0) { it = &model->items[j]; break; }
        if (!it) continue;
        if (unlocked && !it->unlocked) it->unlocked = 1;
        if (progress > it->progress) it->progress = progress;
        if (it->def.target <= 0 && target > 0) it->def.target = target;
        if (it->def.points <= 0 && points > 0) it->def.points = points;
        if (hidden) it->def.hidden = 1;
        updated++;
    }
    model->unlocked_count = 0;
    model->points_earned = 0;
    model->points_total = 0;
    for (int i = 0; i < model->count; i++) {
        model->points_total += model->items[i].def.points;
        if (model->items[i].unlocked) {
            model->unlocked_count++;
            model->points_earned += model->items[i].def.points;
        }
    }
    return updated;
}

int cloud_parse_leaderboard_response(const char *json, struct cloud_leader_view *view)
{
    if (!json || !view) return 0;
    const char *entries = strstr(json, "\"entries\"");
    int n = 0;
    if (entries) {
        const char *p = strchr(entries, '[');
        if (p) {
            p++;
            while (*p && n < CLOUD_MAX_ROWS) {
                while (*p == ' ' || *p == '\n' || *p == '\r' || *p == '\t' || *p == ',') p++;
                if (*p == ']' || *p != '{') break;
                const char *end = strchr(p, '}');
                if (!end) break;
                char obj[1024];
                size_t len = (size_t)(end - p + 1);
                if (len >= sizeof(obj)) len = sizeof(obj) - 1;
                memcpy(obj, p, len);
                obj[len] = '\0';
                struct cloud_leader_row *r = &view->rows[n];
                memset(r, 0, sizeof(*r));
                (void)get_int(obj, "rank", &r->rank);
                (void)get_num(obj, "score", &r->score);
                (void)get_bool(obj, "is_me", &r->is_me);
                char dn[96] = {0}, aid[96] = {0};
                (void)get_string(obj, "display_name", dn, sizeof(dn));
                (void)get_string(obj, "account_id", aid, sizeof(aid));
                cloud_player_label(dn, aid, r->player, sizeof(r->player));
                if (r->is_me) {
                    view->has_me = 1;
                    view->me_rank = r->rank;
                    view->me_score = r->score;
                }
                n++;
                p = end + 1;
            }
        }
    }
    view->nrows = n;
    int total = 0;
    if (get_int(json, "total", &total)) view->total = total;
    else view->total = n;
    const char *me = strstr(json, "\"me\"");
    if (me) {
        const char *obj = strchr(me, '{');
        const char *end = obj ? strchr(obj, '}') : NULL;
        if (obj && end) {
            char buf[256];
            size_t len = (size_t)(end - obj + 1);
            if (len >= sizeof(buf)) len = sizeof(buf) - 1;
            memcpy(buf, obj, len);
            buf[len] = '\0';
            int rank = 0;
            double score = 0;
            if (get_int(buf, "rank", &rank) && get_num(buf, "score", &score)) {
                view->has_me = 1;
                view->me_rank = rank;
                view->me_score = score;
            }
        }
    }
    return n;
}
