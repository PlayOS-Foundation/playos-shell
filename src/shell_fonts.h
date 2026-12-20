/**
 * shell_fonts.h — selectable UI font families (Appearance setting)
 *
 * Pure registry (no raylib): settings persistence, Appearance dropdown and
 * render_util font-face loading all share this list.
 *
 * SPDX-License-Identifier: MIT
 */

#ifndef PLAYOS_SHELL_FONTS_H
#define PLAYOS_SHELL_FONTS_H

struct shell_font_desc {
    const char *id;
    const char *label;
};

int  shell_font_count(void);
const struct shell_font_desc *shell_font_at(int index);
const char *shell_font_id(void);
int  shell_font_index(void);
int  shell_font_valid(const char *id);
int  shell_font_apply(const char *id);

#endif /* PLAYOS_SHELL_FONTS_H */
