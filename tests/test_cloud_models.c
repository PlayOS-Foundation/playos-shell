/* SPDX-License-Identifier: MIT */
/* test_cloud_models.c — S113 pure cloud UI model tests. */
#include "cloud_models.h"
#include "cloud_worker.h"

#include <stdio.h>
#include <string.h>

static int failures;
#define CHECK(cond, msg) do { \
    if (!(cond)) { fprintf(stderr, "FAIL: %s (%s:%d)\n", msg, __FILE__, __LINE__); failures++; } \
} while (0)

static const char *k_manifest =
"{\"id\":\"com.example.cloud-demo\","
 "\"leaderboards\":["
 "{\"id\":\"high\",\"name\":\"High score\",\"score_type\":\"integer\",\"order\":\"higher\",\"unit\":\"pts\"},"
 "{\"id\":\"fast\",\"name\":\"Fast clear\",\"score_type\":\"duration_ms\",\"order\":\"lower\",\"unit\":\"ms\"}],"
 "\"achievements\":["
 "{\"id\":\"first-run\",\"name\":\"First run\",\"description\":\"Finish a run\",\"points\":10},"
 "{\"id\":\"score-100\",\"name\":\"Century\",\"description\":\"Reach 100\",\"points\":25,\"target\":100},"
 "{\"id\":\"secret\",\"name\":\"Secret\",\"description\":\"Hidden one\",\"hidden\":true,\"points\":50}]}";

static const char *k_local_ach =
"{\"v\":1,\"title\":\"com.example.cloud-demo\",\"unlocks\":[\"first-run\"],"
 "\"progress\":{\"score-100\":50},\"pending_unlocks\":[],\"pending_progress\":{}}";

static const char *k_local_lb =
"{\"v\":1,\"title\":\"com.example.cloud-demo\",\"boards\":{"
 "\"high\":{\"local_best\":100,\"pending\":true,\"updated_at\":1},"
 "\"fast\":{\"local_best\":4200,\"pending\":false,\"updated_at\":1}}}";

int main(void)
{
    struct cloud_manifest man;
    CHECK(cloud_parse_manifest(k_manifest, &man) == 1, "parse manifest");
    CHECK(man.nboards == 2 && man.nach == 3, "manifest counts");
    CHECK(strcmp(man.boards[0].id, "high") == 0 && !man.boards[0].lower,
          "higher board parsed");
    CHECK(man.boards[1].lower && strcmp(man.boards[1].score_type, "duration_ms") == 0,
          "lower duration board parsed");
    CHECK(cloud_find_board(&man, "fast") == 1, "find board");
    CHECK(cloud_find_board(&man, "nope") == -1, "missing board");
    CHECK(man.achievements[2].hidden == 1 && man.achievements[2].points == 50,
          "hidden achievement parsed");

    struct cloud_local_ach ach;
    CHECK(cloud_parse_local_achievements(k_local_ach, &ach) == 1, "parse local ach");
    CHECK(ach.nunlocks == 1 && strcmp(ach.unlocks[0], "first-run") == 0,
          "local unlock parsed");
    CHECK(ach.nprogress == 1 && ach.progress_vals[0] == 50.0, "local progress parsed");

    struct cloud_local_board boards[CLOUD_MAX_BOARDS];
    int nb = cloud_parse_local_boards(k_local_lb, boards, CLOUD_MAX_BOARDS);
    CHECK(nb == 2, "parse local boards");
    CHECK(strcmp(boards[0].id, "high") == 0 && boards[0].best == 100.0 &&
          boards[0].pending == 1, "local high board");
    CHECK(boards[1].best == 4200.0 && boards[1].pending == 0, "local fast board");

    struct cloud_trophy_model tm;
    cloud_build_trophies(&man, &ach, &tm);
    CHECK(tm.count == 3, "trophy model count");
    CHECK(tm.unlocked_count == 1 && tm.points_total == 85 &&
          tm.points_earned == 10, "trophy totals");
    double f = cloud_progress_fraction(&tm.items[1]);
    CHECK(f > 0.49 && f < 0.51, "progress fraction 50/100");

    char name[128], desc[256];
    cloud_mask_text(&tm.items[2], name, sizeof(name), desc, sizeof(desc));
    CHECK(strcmp(name, "Hidden trophy") == 0 &&
          strcmp(desc, "Unlock to reveal") == 0, "hidden trophy masked");

    struct cloud_ach_item unlocked_secret = tm.items[2];
    unlocked_secret.unlocked = 1;
    cloud_mask_text(&unlocked_secret, name, sizeof(name), desc, sizeof(desc));
    CHECK(strcmp(name, "Secret") == 0 && strcmp(desc, "Hidden one") == 0,
          "unlocked hidden revealed");

    struct cloud_game_summary sum;
    cloud_summary(&man, &ach, boards, nb, &sum);
    CHECK(sum.total == 3 && sum.unlocked == 1 && sum.points == 10 &&
          sum.boards == 2 && sum.has_best && sum.best == 100.0, "game summary");

    char seen[2][96] = { "first-run", "score-100" };
    char fresh[8][96];
    int nf = cloud_new_unlocks(&tm, (const char (*)[96])seen, 2, fresh, 8);
    CHECK(nf == 0, "no new unlocks when all seen");
    char seen0[1][96] = { "other" };
    nf = cloud_new_unlocks(&tm, (const char (*)[96])seen0, 1, fresh, 8);
    CHECK(nf == 1 && strcmp(fresh[0], "first-run") == 0, "new unlock detected");

    char score[64];
    cloud_format_score(1234.0, &man.boards[0], score, sizeof(score));
    CHECK(strcmp(score, "1234 pts") == 0, "integer score format");
    cloud_format_score(4200.0, &man.boards[1], score, sizeof(score));
    CHECK(strcmp(score, "0:04.200") == 0, "duration score format");
    cloud_player_label(NULL, "abcdefghijkl", score, sizeof(score));
    CHECK(strcmp(score, "Player abcdefgh") == 0, "privacy-safe player label");
    cloud_player_label("Alice", "abcdefghijkl", score, sizeof(score));
    CHECK(strcmp(score, "Alice") == 0, "display name label");
    {
        char long_name[61];
        memset(long_name, 'A', 60);
        long_name[60] = '\0';
        cloud_player_label(long_name, NULL, score, sizeof(score));
        CHECK(strlen(score) == 60 &&
              strncmp(score, long_name, 60) == 0,
              "long display name kept in full");
    }

    cloud_status_label(0, 0, 0, 0, score, sizeof(score));
    CHECK(strcmp(score, "Link account to sync") == 0, "unlinked label");
    cloud_status_label(1, 1, 0, 1, score, sizeof(score));
    CHECK(strcmp(score, "Offline - showing local data") == 0, "offline error label");
    cloud_status_label(1, 0, 1, 0, score, sizeof(score));
    CHECK(strcmp(score, "Refreshing...") == 0, "refreshing label");
    cloud_status_label(1, 0, 0, 0, score, sizeof(score));
    CHECK(strcmp(score, "Online") == 0, "online label");

    const char *online =
        "{\"achievements\":["
        "{\"id\":\"first-run\",\"unlocked\":true,\"points\":10,\"progress\":1},"
        "{\"id\":\"score-100\",\"unlocked\":true,\"points\":25,\"progress\":100},"
        "{\"id\":\"secret\",\"hidden\":true,\"unlocked\":false,\"points\":50}]}";
    CHECK(cloud_parse_achievement_list(online, &tm) == 3, "online achievement parse");
    CHECK(tm.unlocked_count == 2 && tm.points_earned == 35, "online merge counts");
    CHECK(tm.items[1].unlocked && tm.items[1].progress >= 100.0,
          "online progress merge monotonic");

    const char *lb =
        "{\"board\":{\"id\":\"high\"},\"entries\":["
        "{\"rank\":1,\"account_id\":\"acct-123456789\",\"display_name\":null,\"score\":250,\"is_me\":false},"
        "{\"rank\":2,\"account_id\":\"me\",\"display_name\":\"Nik\",\"score\":100,\"is_me\":true}],"
        "\"me\":{\"rank\":2,\"score\":100},\"total\":2}";
    struct cloud_leader_view view;
    memset(&view, 0, sizeof(view));
    CHECK(cloud_parse_leaderboard_response(lb, &view) == 2, "parse leaderboard response");
    CHECK(view.nrows == 2 && view.total == 2 && view.has_me &&
          view.me_rank == 2 && view.me_score == 100.0, "leaderboard me parsed");
    CHECK(strcmp(view.rows[0].player, "Player acct-123") == 0,
          "leaderboard privacy label");
    CHECK(strcmp(view.rows[1].player, "Nik") == 0 && view.rows[1].is_me,
          "leaderboard display name");

    struct cloud_refresh_guard g;
    cloud_refresh_init(&g);
    int gen1 = cloud_refresh_begin(&g);
    int gen2 = cloud_refresh_begin(&g);
    CHECK(gen1 == 1 && gen2 == 2 && g.refreshing, "refresh begin increments");
    CHECK(cloud_refresh_complete(&g, gen1, 0) == 0, "stale result ignored");
    CHECK(g.refreshing && g.generation == 2, "stale keeps refreshing");
    CHECK(cloud_refresh_complete(&g, gen2, 0) == 1, "current result applied");
    CHECK(!g.refreshing && !g.pending && g.last_rc == 0, "refresh completed");

    if (failures) {
        fprintf(stderr, "%d cloud model failure(s)\n", failures);
        return 1;
    }
    printf("cloud_models: OK\n");
    return 0;
}
