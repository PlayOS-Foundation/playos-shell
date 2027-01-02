/**
 * motion.c — pure motion-easing helper honouring reduce-motion (P2-S3)
 *
 * SPDX-License-Identifier: MIT
 */

#include "motion.h"

#include <math.h>

float
shell_motion_ease(float current, float target, float dt, float tau, bool enabled)
{
    float k;

    if (!enabled)
        return target;
    if (!isfinite(target))
        return isfinite(current) ? current : 0.0f;
    if (!(dt > 0.0f) || !(tau > 0.0f))
        return target;
    if (!isfinite(current))
        return target;
    k = 1.0f - expf(-dt / tau);
    return current + (target - current) * k;
}
