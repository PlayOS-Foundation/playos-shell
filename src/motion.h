/**
 * motion.h — pure motion-easing helper honouring reduce-motion (P2-S3)
 *
 * SPDX-License-Identifier: MIT
 */

#ifndef PLAYOS_MOTION_H
#define PLAYOS_MOTION_H

#include <stdbool.h>

float shell_motion_ease(float current, float target, float dt, float tau,
                        bool enabled);

#endif /* PLAYOS_MOTION_H */
