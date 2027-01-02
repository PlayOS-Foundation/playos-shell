/**
 * test_strings.c — P3-S5 host tests for the localization string seam
 *
 * Covers lookup, missing/partial locale fallback, format placeholders,
 * pseudo-locale expansion and the generated font-codepoint table.
 *
 * SPDX-License-Identifier: MIT
 */

#define _POSIX_C_SOURCE 200809L

#include "shell_strings.h"
#include "shell_font_codepoints.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int failures;
#define CHECK(cond, msg) do { \
    if (!(cond)) { \
        fprintf(stderr, "FAIL: %s (%s:%d)\n", msg, __FILE__, __LINE__); \
        failures++; \
    } \
} while (0)

static int
has_cp(int cp)
{
    for (int i = 0; i < SHELL_FONT_CODEPOINT_COUNT; i++)
        if (k_shell_font_codepoints[i] == cp)
            return 1;
    return 0;
}

int
main(void)
{
    char buf[128];

    CHECK(SHELL_STR_COUNT > 50, "table is populated");
    CHECK(strcmp(shell_str_en(SHELL_STR_ABOUT_TITLE), "About") == 0,
          "English table text");
    CHECK(strcmp(shell_str_en(SHELL_STR_STORE_INSTALLED_SUFFIX),
                 "  \xE2\x80\xA2  Installed ") == 0,
          "punctuation in table text");

    /* Invalid ids return an empty string, never NULL. */
    CHECK(strcmp(shell_str_en((enum shell_str_id)-1), "") == 0,
          "negative id is empty");
    CHECK(strcmp(shell_str_en(SHELL_STR_COUNT), "") == 0,
          "out-of-range id is empty");

    for (int i = 0; i < SHELL_STR_COUNT; i++) {
        const char *v = shell_str_en((enum shell_str_id)i);
        CHECK(v != NULL, "every id has text pointer");
        if ((enum shell_str_id)i != SHELL_STR_EMPTY)
            CHECK(v[0] != '\0', "every non-EMPTY id has text");
        CHECK(strstr(v, "%n") == NULL, "no %n conversion");
    }

    /* Format strings are safe with their expected arguments. */
    snprintf(buf, sizeof(buf), shell_str_en(SHELL_STR_INSTALLER_LABEL_FMT),
             "nvme0n1", 128ULL);
    CHECK(strcmp(buf, "nvme0n1 - 128 GB") == 0, "installer label format");
    snprintf(buf, sizeof(buf), shell_str_en(SHELL_STR_FREE_OF_FMT),
             "10 GB", "64 GB");
    CHECK(strcmp(buf, "10 GB free of 64 GB") == 0, "free-of format");
    snprintf(buf, sizeof(buf), shell_str_en(SHELL_STR_ABOUT_STORAGE_FMT),
             12ULL, 64ULL);
    CHECK(strcmp(buf, "12 MB free of 64 MB") == 0, "about storage format");
    snprintf(buf, sizeof(buf), shell_str_en(SHELL_STR_LIB_PAGE_FMT), 2, 5, 42);
    CHECK(strstr(buf, "Page 2 / 5") != NULL &&
          strstr(buf, "42 games") != NULL, "library page format");

    /* Locale registry, validation and fallback to English. */
    CHECK(strcmp(shell_strings_locale(), "en") == 0, "default locale en");
    CHECK(shell_strings_lang_count() >= 2, "locale registry populated");
    CHECK(shell_strings_lang_at(0) &&
          strcmp(shell_strings_lang_at(0)->id, "en") == 0,
          "first locale is en");
    CHECK(shell_strings_lang_at(1) &&
          strcmp(shell_strings_lang_at(1)->id, "fr") == 0 &&
          shell_strings_lang_at(1)->label &&
          shell_strings_lang_at(1)->label[0] != '\0',
          "second locale is fr with a label");
    CHECK(shell_strings_lang_at(-1) == NULL &&
          shell_strings_lang_at(shell_strings_lang_count()) == NULL,
          "lang_at bounds checked");
    CHECK(shell_strings_lang_valid("en"), "en is valid");
    CHECK(shell_strings_lang_valid("fr"), "fr is valid (partial locale)");
    CHECK(!shell_strings_lang_valid(NULL), "NULL is invalid");
    CHECK(!shell_strings_lang_valid(""), "empty is invalid");
    CHECK(!shell_strings_lang_valid("xx"), "unknown locale is invalid");
    CHECK(!shell_strings_lang_valid("EN"), "locale ids are case-sensitive");
    CHECK(shell_strings_set_locale("en") == 0, "set en");
    CHECK(shell_strings_set_locale("fr") == 0, "set fr");
    CHECK(strcmp(shell_strings_locale(), "fr") == 0, "active locale fr");
    CHECK(strcmp(shell_str_for_locale(NULL, SHELL_STR_ABOUT_TITLE),
                 "About") == 0, "NULL locale falls back");
    CHECK(strcmp(shell_str_for_locale("", SHELL_STR_ABOUT_TITLE),
                 "About") == 0, "empty locale falls back");
    CHECK(strcmp(shell_str_for_locale("xx", SHELL_STR_ABOUT_TITLE),
                 "About") == 0, "unknown locale falls back");
    CHECK(strcmp(shell_str_for_locale("en", SHELL_STR_ABOUT_TITLE),
                 "About") == 0, "en returns English");
    CHECK(strcmp(shell_str_for_locale("fr", SHELL_STR_ABOUT_TITLE),
                 "\xC3\x80 propos") == 0, "fr partial override");
    CHECK(strcmp(shell_str_for_locale("fr", SHELL_STR_DASH),
                 "--") == 0, "fr missing id falls back to English");
    CHECK(strcmp(shell_str(SHELL_STR_ABOUT_TITLE),
                 "\xC3\x80 propos") == 0,
          "shell_str resolves the active locale");
    CHECK(shell_strings_set_locale("xx") == -1, "invalid locale rejected");
    CHECK(strcmp(shell_strings_locale(), "en") == 0,
          "invalid locale falls back to en");
    CHECK(strcmp(shell_str(SHELL_STR_ABOUT_TITLE), "About") == 0,
          "shell_str returns English after fallback");

    /* fr overrides keep every printf placeholder identical to English. */
    for (int i = 0; i < SHELL_STR_COUNT; i++) {
        const char *en = shell_str_en((enum shell_str_id)i);
        const char *fr = shell_str_for_locale("fr", (enum shell_str_id)i);
        const char *a = en;
        const char *b = fr;
        CHECK(fr != NULL, "fr lookup returns text pointer");
        if ((enum shell_str_id)i != SHELL_STR_EMPTY)
            CHECK(fr[0] != '\0', "fr lookup returns text");
        for (;;) {
            while (*a && *a != '%') a++;
            while (*b && *b != '%') b++;
            if (!*a || !*b) {
                CHECK(*a == *b, "fr placeholder count matches English");
                break;
            }
            /* Compare the conversion prefix (%s, %llu, %d, ...). */
            {
                const char *ae = a + 1;
                const char *be = b + 1;
                while (*ae && strchr("lu", *ae)) ae++;
                while (*be && strchr("lu", *be)) be++;
                CHECK(ae - a == be - b &&
                      strncmp(a, b, (size_t)(ae - a)) == 0,
                      "fr placeholder specifier matches English");
                a = ae;
                b = be;
            }
        }
    }

    /* English default when the pseudo-locale is off. */
    unsetenv("PLAYOS_PSEUDO_LOCALE");
    CHECK(!shell_strings_pseudo_enabled(), "pseudo off by default");
    CHECK(strcmp(shell_str(SHELL_STR_ABOUT_TITLE), "About") == 0,
          "shell_str returns English when pseudo off");

    /* Dev pseudo-locale: wider text with accented glyphs, deterministic. */
    setenv("PLAYOS_PSEUDO_LOCALE", "1", 1);
    shell_strings_set_locale("fr");
    {
        const char *pf = shell_str(SHELL_STR_ON);
        CHECK(strncmp(pf, "[!! ", 4) == 0, "pseudo wraps localized text");
        CHECK(strstr(pf, "\xC3\xA9") != NULL,
              "pseudo expands localized accents");
    }
    shell_strings_set_locale("en");
    CHECK(shell_strings_pseudo_enabled(), "pseudo enabled by env");
    {
        const char *pseudo = shell_str(SHELL_STR_ABOUT_TITLE);
        const char *again = shell_str(SHELL_STR_ABOUT_TITLE);
        CHECK(strncmp(pseudo, "[!! ", 4) == 0 &&
              strcmp(pseudo + strlen(pseudo) - 4, " !!]") == 0,
              "pseudo wrapper");
        CHECK(strstr(pseudo, "\xC3\x81") != NULL,
              "pseudo maps A to accented U+00C1");
        CHECK(strstr(pseudo, "\xC3\xB6") != NULL,
              "pseudo maps o to accented U+00F6");
        CHECK(strlen(pseudo) > strlen("About"), "pseudo expands length");
        CHECK(strcmp(pseudo, again) == 0, "pseudo expansion deterministic");
    }
    setenv("PLAYOS_PSEUDO_LOCALE", "2", 1);
    {
        const char *wide = shell_str(SHELL_STR_ABOUT_TITLE);
        const char *first_o = strstr(wide, "\xC3\xB6");
        const char *normal = NULL;
        CHECK(strncmp(wide, "[!! ", 4) == 0 &&
              strcmp(wide + strlen(wide) - 4, " !!]") == 0,
              "stress pseudo wrapper");
        CHECK(first_o != NULL && strstr(first_o + 1, "\xC3\xB6") != NULL,
              "stress pseudo repeats the expanded text");
        unsetenv("PLAYOS_PSEUDO_LOCALE");
        setenv("PLAYOS_PSEUDO_LOCALE", "1", 1);
        normal = shell_str(SHELL_STR_ABOUT_TITLE);
        CHECK(strlen(wide) > strlen(normal),
              "stress pseudo is longer than normal pseudo");
        setenv("PLAYOS_PSEUDO_LOCALE", "2", 1);
    }
    unsetenv("PLAYOS_PSEUDO_LOCALE");

    /* Generated codepoint table: sorted, unique, extended with Latin accents. */
    CHECK(SHELL_FONT_CODEPOINT_COUNT > 96, "extended codepoint table");
    for (int i = 1; i < SHELL_FONT_CODEPOINT_COUNT; i++)
        CHECK(k_shell_font_codepoints[i] > k_shell_font_codepoints[i - 1],
              "codepoint table sorted and unique");
    for (int c = 0x20; c <= 0x7E; c++)
        CHECK(has_cp(c), "ASCII codepoint present");
    CHECK(has_cp(0x2022), "bullet present");
    CHECK(has_cp(0x00E1) && has_cp(0x00E9) && has_cp(0x00F6),
          "lowercase accents present");
    CHECK(has_cp(0x00C1) && has_cp(0x00C9) && has_cp(0x00CD) &&
          has_cp(0x00D6) && has_cp(0x00DC),
          "pseudo uppercase accents present");
    CHECK(has_cp(0x20AC) && has_cp(0x2014) && has_cp(0x2026),
          "euro, em dash and ellipsis present");

    if (failures) {
        fprintf(stderr, "test_strings: %d failure(s)\n", failures);
        return 1;
    }
    printf("test_strings: all checks passed\n");
    return 0;
}
