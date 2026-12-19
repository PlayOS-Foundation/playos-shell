/**
 * test_sdf_math.c — host tests for pure-C SDF formulas (Sprint 75)
 *
 * SPDX-License-Identifier: MIT
 */

#include "sdf_math.h"

#include <math.h>
#include <stdio.h>

static int failures;

#define CHECK_NEAR(actual, expected, eps, msg) do { \
    float _a = (actual), _e = (expected); \
    if (fabsf(_a - _e) > (eps)) { \
        fprintf(stderr, "FAIL: %s: got %.4f expected %.4f (%s:%d)\n", \
                (msg), (double)_a, (double)_e, __FILE__, __LINE__); \
        failures++; \
    } \
} while (0)

#define CHECK(cond, msg) do { \
    if (!(cond)) { \
        fprintf(stderr, "FAIL: %s (%s:%d)\n", (msg), __FILE__, __LINE__); \
        failures++; \
    } \
} while (0)

int
main(void)
{
    /* Rounded box: centre, edges, outside, rounded corners. */
    CHECK_NEAR(sdf_round_box(0, 0, 0, 0, 10, 5, 0), -5.0f, 0.001f,
               "box centre");
    CHECK_NEAR(sdf_round_box(10, 0, 0, 0, 10, 5, 0), 0.0f, 0.001f,
               "box right edge");
    CHECK_NEAR(sdf_round_box(12, 0, 0, 0, 10, 5, 0), 2.0f, 0.001f,
               "box outside");
    CHECK_NEAR(sdf_round_box(0, 7, 0, 0, 10, 5, 0), 2.0f, 0.001f,
               "box bottom outside");
    CHECK_NEAR(sdf_round_box(8, 3, 0, 0, 10, 5, 2), -2.0f, 0.001f,
               "rounded corner centre");
    CHECK_NEAR(sdf_round_box(10, 5, 0, 0, 10, 5, 2), 0.828427f, 0.002f,
               "rounded corner diagonal");
    CHECK_NEAR(sdf_round_box(10, 3, 0, 0, 10, 5, 2), 0.0f, 0.001f,
               "rounded corner tangent");

    /* Degenerate/invalid dimensions clamp safely. */
    CHECK_NEAR(sdf_round_box(0, 0, 0, 0, -5, -5, -1), 0.0f, 0.001f,
               "negative half extents clamp");
    CHECK_NEAR(sdf_round_box(0, 0, 0, 0, 10, 5, 100), -5.0f, 0.001f,
               "oversized radius clamps");

    /* Outward rounded-rect outline: outer grows by thick, nominal is a hole. */
    CHECK_NEAR(sdf_round_box_outline(0, 0, 0, 0, 10, 5, 0, 2),
               5.0f, 0.001f, "outline centre is outside ring");
    CHECK_NEAR(sdf_round_box_outline(10, 0, 0, 0, 10, 5, 0, 2),
               0.0f, 0.001f, "outline inner boundary");
    CHECK_NEAR(sdf_round_box_outline(11, 0, 0, 0, 10, 5, 0, 2),
               -1.0f, 0.001f, "outline body");
    CHECK_NEAR(sdf_round_box_outline(12, 0, 0, 0, 10, 5, 0, 2),
               0.0f, 0.001f, "outline outer boundary");
    CHECK_NEAR(sdf_round_box_outline(13, 0, 0, 0, 10, 5, 0, 2),
               1.0f, 0.001f, "outline outside");

    /* Circles and rings. */
    CHECK_NEAR(sdf_circle(0, 0, 0, 0, 10), -10.0f, 0.001f,
               "circle centre");
    CHECK_NEAR(sdf_circle(10, 0, 0, 0, 10), 0.0f, 0.001f,
               "circle edge");
    CHECK_NEAR(sdf_circle(12, 0, 0, 0, 10), 2.0f, 0.001f,
               "circle outside");
    CHECK_NEAR(sdf_ring(0, 0, 0, 0, 5, 10), 5.0f, 0.001f,
               "ring hole centre");
    CHECK_NEAR(sdf_ring(5, 0, 0, 0, 5, 10), 0.0f, 0.001f,
               "ring inner edge");
    CHECK_NEAR(sdf_ring(7, 0, 0, 0, 5, 10), -2.0f, 0.001f,
               "ring body");
    CHECK_NEAR(sdf_ring(10, 0, 0, 0, 5, 10), 0.0f, 0.001f,
               "ring outer edge");
    CHECK_NEAR(sdf_ring(12, 0, 0, 0, 5, 10), 2.0f, 0.001f,
               "ring outside");
    CHECK_NEAR(sdf_ring(7, 0, 0, 0, 10, 5), -2.0f, 0.001f,
               "ring swaps reversed radii");
    CHECK_NEAR(sdf_ring(0, 0, 0, 0, 0, 10), -10.0f, 0.001f,
               "ring with zero inner behaves as disk");

    /* Arc ring: angular boundaries and wrap-around. */
    CHECK_NEAR(sdf_arc_ring(7, 0, 0, 0, 5, 10, 0, 360), -2.0f, 0.001f,
               "full arc equals ring body");
    CHECK_NEAR(sdf_arc_ring(4, 4, 0, 0, 5, 10, 0, 90), -0.656854f, 0.002f,
               "quarter arc inside");
    CHECK_NEAR(sdf_arc_ring(0, 7, 0, 0, 5, 10, 0, 90), 0.0f, 0.001f,
               "quarter arc angle edge");
    CHECK(sdf_arc_ring(-7, 0, 0, 0, 5, 10, 0, 90) > 1.0f,
          "quarter arc outside angle");
    CHECK_NEAR(sdf_arc_ring(7, 0, 0, 0, 5, 10, -10, 10), -1.221731f, 0.002f,
               "arc spans zero degrees near angular edge");
    CHECK(sdf_arc_ring(-7, 0, 0, 0, 5, 10, -10, 10) > 10.0f,
          "arc opposite side outside");
    CHECK(sdf_arc_ring(7, 0, 0, 0, 5, 10, 10, 10) > 1.0f,
          "empty arc is outside");

    /* Coverage mapping. */
    CHECK_NEAR(sdf_coverage(-2.0f), 1.0f, 0.001f, "coverage deep inside");
    CHECK_NEAR(sdf_coverage(-0.5f), 1.0f, 0.001f, "coverage inner edge");
    CHECK_NEAR(sdf_coverage(0.0f), 0.5f, 0.001f, "coverage boundary");
    CHECK_NEAR(sdf_coverage(0.25f), 0.25f, 0.001f, "coverage fractional");
    CHECK_NEAR(sdf_coverage(0.5f), 0.0f, 0.001f, "coverage outer edge");
    CHECK_NEAR(sdf_coverage(2.0f), 0.0f, 0.001f, "coverage far outside");

    if (failures) {
        fprintf(stderr, "%d failure(s)\n", failures);
        return 1;
    }
    printf("sdf_math: all checks passed\n");
    return 0;
}
