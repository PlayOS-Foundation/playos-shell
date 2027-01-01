/**
 * test_render_math.c — P1-S3 host tests for the pure render-math helpers
 *
 * SPDX-License-Identifier: MIT
 */

#include "render_math.h"

#include <math.h>
#include <stdio.h>

static int failures;
#define CHECK(cond, msg) do { \
    if (!(cond)) { \
        fprintf(stderr, "FAIL: %s (%s:%d)\n", msg, __FILE__, __LINE__); \
        failures++; \
    } \
} while (0)

int
main(void)
{
    /* ── render_gradient_range_span ───────────────────────────────────── */
    CHECK(render_gradient_range_span(0.0f, 0.0f) == 1.0f,
          "zero span clamps to 1");
    CHECK(render_gradient_range_span(100.0f, 50.0f) == 1.0f,
          "negative span clamps to 1");
    CHECK(render_gradient_range_span(10.0f, 10.5f) == 1.0f,
          "sub-1px span clamps to 1");
    CHECK(render_gradient_range_span(100.0f, 101.0f) == 1.0f,
          "exactly 1px span stays 1");
    CHECK(render_gradient_range_span(0.0f, 16.0f) == 16.0f,
          "16px span preserved");
    CHECK(render_gradient_range_span(100.0f, 116.0f) == 16.0f,
          "offset 16px span preserved");
    CHECK(render_gradient_range_span(5.0f, NAN) == 1.0f,
          "NaN span clamps to 1");

    /* ── render_uniforms_valid ────────────────────────────────────────── */
    {
        int ok[3] = { 0, 3, 1 };
        int neg_first[3] = { -1, 0, 2 };
        int neg_last[3] = { 0, 1, -2 };

        CHECK(render_uniforms_valid(ok, 3) == 1, "all locations resolved");
        CHECK(render_uniforms_valid(neg_first, 3) == 0,
              "-1 first location rejected");
        CHECK(render_uniforms_valid(neg_last, 3) == 0,
              "-1 last location rejected");
        CHECK(render_uniforms_valid(ok, 0) == 0, "zero count rejected");
        CHECK(render_uniforms_valid(ok, -1) == 0, "negative count rejected");
        CHECK(render_uniforms_valid(NULL, 3) == 0, "NULL rejected");
    }

    if (failures) {
        fprintf(stderr, "test_render_math: %d failure(s)\n", failures);
        return 1;
    }
    printf("test_render_math: all checks passed\n");
    return 0;
}
