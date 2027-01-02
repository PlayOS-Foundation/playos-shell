/**
 * shell_strings.c — localization string seam (P3-S5)
 *
 * SPDX-License-Identifier: MIT
 */

#include "shell_strings.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char *const k_en[SHELL_STR_COUNT] = {
#define SHELL_STR_EN_TEXT(name, text) text,
    SHELL_STRINGS(SHELL_STR_EN_TEXT)
#undef SHELL_STR_EN_TEXT
};

static char g_locale[8] = "en";

static const struct shell_lang_desc k_langs[] = {
    { "en", "English" },
    { "fr", "Fran\303\247ais" },
};

const char *
shell_str_en(enum shell_str_id id)
{
    if ((int)id < 0 || (int)id >= SHELL_STR_COUNT)
        return "";
    return k_en[id];
}

int
shell_strings_lang_count(void)
{
    return (int)(sizeof(k_langs) / sizeof(k_langs[0]));
}

const struct shell_lang_desc *
shell_strings_lang_at(int index)
{
    if (index < 0 || index >= shell_strings_lang_count())
        return NULL;
    return &k_langs[index];
}

const char *
shell_str_for_locale(const char *locale, enum shell_str_id id)
{
    if ((int)id < 0 || (int)id >= SHELL_STR_COUNT)
        return "";
    if (locale && strcmp(locale, "fr") == 0) {
        switch (id) {
#define SHELL_FR_CASE(name, text) case SHELL_STR_##name: return text;
            SHELL_FR_STRINGS(SHELL_FR_CASE)
#undef SHELL_FR_CASE
        default:
            break;
        }
    }
    return shell_str_en(id);
}

int
shell_strings_lang_valid(const char *lang)
{
    if (!lang)
        return 0;
    for (int i = 0; i < shell_strings_lang_count(); i++)
        if (strcmp(k_langs[i].id, lang) == 0)
            return 1;
    return 0;
}

int
shell_strings_set_locale(const char *lang)
{
    if (!shell_strings_lang_valid(lang)) {
        snprintf(g_locale, sizeof(g_locale), "en");
        return -1;
    }
    snprintf(g_locale, sizeof(g_locale), "%s", lang);
    return 0;
}

const char *
shell_strings_locale(void)
{
    return g_locale;
}

int
shell_strings_pseudo_enabled(void)
{
    const char *v = getenv("PLAYOS_PSEUDO_LOCALE");
    return v && v[0] && strcmp(v, "0") != 0;
}

/* 1 = normal pseudo text, 2 = extra-wide overflow stress (value "2"). */
static int
pseudo_level(void)
{
    const char *v = getenv("PLAYOS_PSEUDO_LOCALE");
    if (!v || !v[0] || strcmp(v, "0") == 0)
        return 0;
    return strcmp(v, "2") == 0 ? 2 : 1;
}

/* Pseudo-locale: widen strings and exercise accented glyphs (P3-S5 T4). */
static const char *
pseudo_char(char c)
{
    switch (c) {
    case 'a': return "\xC3\xA1"; /* á */
    case 'e': return "\303\251"; /* é */
    case 'i': return "\xC3\xAD"; /* í */
    case 'o': return "\xC3\xB6"; /* ö */
    case 'u': return "\xC3\xBC"; /* ü */
    case 'n': return "\xC3\xB1"; /* ñ */
    case 'c': return "\303\247"; /* ç */
    case 'y': return "\xC3\xBD"; /* ý */
    case 'A': return "\xC3\x81"; /* Á */
    case 'E': return "\303\211"; /* É */
    case 'I': return "\xC3\x8D"; /* Í */
    case 'O': return "\xC3\x96"; /* Ö */
    case 'U': return "\xC3\x9C"; /* Ü */
    case 'N': return "\xC3\x91"; /* Ñ */
    case 'C': return "\xC3\x87"; /* Ç */
    case 'Y': return "\xC3\x9D"; /* Ý */
    default: return NULL;
    }
}

static const char *
pseudo_expand(const char *in, int level)
{
    static char slots[16][512];
    static int slot;
    char *out = slots[slot++ & 15];
    size_t n = 0;
    const char *prefix = "[!! ";
    const char *suffix = " !!]";

    for (const char *p = prefix; *p && n + 1 < 512; p++)
        out[n++] = *p;
    for (const char *p = in; p && *p; ) {
        const char *rep = pseudo_char(*p);
        if (rep) {
            size_t rlen = strlen(rep);
            if (n + rlen + 1 >= 512)
                break;
            memcpy(out + n, rep, rlen);
            n += rlen;
            p++;
        } else {
            size_t clen = 1;
            unsigned char c = (unsigned char)*p;
            if ((c & 0xE0) == 0xC0) clen = 2;
            else if ((c & 0xF0) == 0xE0) clen = 3;
            else if ((c & 0xF8) == 0xF0) clen = 4;
            if (n + clen + 1 >= 512)
                break;
            for (size_t i = 0; i < clen && p[i]; i++)
                out[n++] = p[i];
            p += clen;
        }
    }
    if (level >= 2) {
        /* Overflow stress: repeat the expanded text twice more. */
        size_t copy_len = n - strlen(prefix);
        for (int r = 0; r < 2; r++) {
            if (n + 1 + copy_len + 1 < 512) {
                out[n++] = ' ';
                memcpy(out + n, out + strlen(prefix), copy_len);
                n += copy_len;
            }
        }
    }
    for (const char *p = suffix; *p && n + 1 < 512; p++)
        out[n++] = *p;
    out[n] = '\0';
    return out;
}

const char *
shell_str(enum shell_str_id id)
{
    const char *base = shell_str_for_locale(g_locale, id);
    int level = pseudo_level();
    if (level == 0)
        return base;
    return pseudo_expand(base, level);
}
