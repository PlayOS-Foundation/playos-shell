/**
 * shell_strings.h — localization string seam (P3-S5)
 *
 * English defaults live in the SHELL_STRINGS X-macro table; screens and pure
 * models fetch text through shell_str(id). Missing/unknown locales fall back
 * to English; PLAYOS_PSEUDO_LOCALE=1 expands strings with accented glyphs
 * (dev-only overflow/glyph check). Pure C: host-testable, no raylib/IPC.
 *
 * SPDX-License-Identifier: MIT
 */

#ifndef PLAYOS_SHELL_STRINGS_H
#define PLAYOS_SHELL_STRINGS_H

#define SHELL_STRINGS(X) \
    /* shared values */ \
    X(UNKNOWN, "unknown") \
    X(DASH, "--") \
    X(ON, "On") \
    X(OFF, "Off") \
    X(PLAYER_HANDLE, "@player") \
    X(GUEST, "Guest") \
    X(NOT_AVAILABLE, "Not available") \
    /* font family labels (shell_fonts.c) */ \
    X(FONT_DEFAULT, "PlayOS Default") \
    X(FONT_INTER, "Inter") \
    X(FONT_UBUNTU, "Ubuntu derivative PlayOS") \
    X(FONT_PLEX, "PlayOS Sans") \
    /* system/power labels and values (system_model.c) */ \
    X(SYS_CHECK_UPDATE, "Check for Update") \
    X(SYS_APPLY_UPDATE, "Apply Update") \
    X(SYS_RESTART_APPLY, "Restart to Apply") \
    X(SYS_INSTALL, "Install PlayOS") \
    X(SYS_SCREENSHOT, "Screenshot") \
    X(SYS_ABOUT, "About") \
    X(SYS_DATE_TIME, "Date & Time") \
    X(SYS_TROPHIES, "Trophies") \
    X(SYS_ACCOUNT, "Account") \
    X(SYS_SWITCH_USER, "Switch User") \
    X(SYS_LOG_OUT, "Log Out") \
    X(SYS_DEVELOPER, "Developer") \
    X(PWR_SLEEP, "Sleep") \
    X(PWR_RESTART, "Restart") \
    X(PWR_POWER_OFF, "Power Off") \
    X(VAL_UNAVAILABLE, "unavailable") \
    X(VAL_OPEN, "Open") \
    X(VAL_CHECKING, "checking") \
    X(VAL_READY, "ready") \
    X(VAL_APPLYING, "applying") \
    X(VAL_APPLIED, "applied") \
    X(VAL_SCANNING, "scanning") \
    X(VAL_FOUND, "found") \
    X(VAL_USB, "USB") \
    X(VAL_SIGN_IN_AGAIN, "Sign in again") \
    X(VAL_LINKED, "Linked") \
    X(VAL_NOT_LINKED, "Not linked") \
    X(VAL_SIGN_IN, "Sign in") \
    /* installer labels (installer_model.c) */ \
    X(INSTALLER_DISK, "disk") \
    X(INSTALLER_LABEL_FMT, "%s - %llu GB") \
    /* storage model (storage_model.c) */ \
    X(STOR_MOUNTED, "Mounted") \
    X(STOR_EJECTED, "Ejected") \
    X(STOR_UNSUPPORTED, "Unsupported format") \
    X(STOR_MOUNT_FAILED, "Mount failed") \
    X(STOR_NO_CARD, "No card") \
    X(STOR_UNAVAILABLE, "Unavailable") \
    X(STOR_DETAIL_MOUNTED, "Read-only. Safe eject before removing the card.") \
    X(STOR_DETAIL_EJECTED, "Remove the card. Re-insert it to mount again.") \
    X(STOR_DETAIL_UNSUPPORTED, "Supported formats: FAT32, exFAT and ext4.") \
    X(STOR_DETAIL_ERROR, "The card could not be mounted.") \
    X(STOR_DETAIL_EMPTY, "Insert a microSD card into the slot.") \
    X(STOR_DETAIL_UNAVAILABLE, "Card status is unavailable.") \
    X(FREE_OF_FMT, "%s free of %s") \
    /* About screen */ \
    X(ABOUT_TITLE, "About") \
    X(ABOUT_SUBTITLE, "Build and device information") \
    X(ABOUT_VERSION, "Version") \
    X(ABOUT_SPEC_COMMIT, "Spec commit") \
    X(ABOUT_SHELL_COMMIT, "Shell commit") \
    X(ABOUT_DEVICE, "Device") \
    X(ABOUT_OS, "OS") \
    X(ABOUT_KERNEL, "Kernel") \
    X(ABOUT_DATA_STORAGE, "Data storage") \
    X(ABOUT_SESSION_MODEL, "PlayOS Session") \
    X(ABOUT_SESSION_OS, "desktop session (no sandbox)") \
    X(ABOUT_STORAGE_FMT, "%llu MB free of %llu MB") \
    /* Storage screen */ \
    X(STORAGE_TITLE, "Storage") \
    X(STORAGE_SUBTITLE, "Internal storage and removable microSD") \
    X(STORAGE_EJECT_HINT, "Press A to eject") \
    X(STORAGE_ROW_INTERNAL, "Internal storage") \
    X(STORAGE_ROW_CARD, "Card") \
    X(STORAGE_ROW_LABEL, "Label") \
    X(STORAGE_ROW_FORMAT, "Format") \
    X(STORAGE_ROW_CAPACITY, "Capacity") \
    X(STORAGE_ROW_SAFE_EJECT, "Safe eject") \
    X(STORAGE_TOAST_NO_CARD, "No card to eject") \
    X(STORAGE_TOAST_EJECTED, "Card ejected - safe to remove") \
    X(STORAGE_TOAST_BUSY, "Card is in use - close files first") \
    X(STORAGE_TOAST_EJECT_FAILED, "Eject failed") \
    /* Home screen */ \
    X(HOME_STORE_LABEL, "PLAYOS STORE") \
    X(HOME_LIBRARY_LABEL, "GAME LIBRARY") \
    X(HOME_GAME_FALLBACK, "Game") \
    X(HOME_NO_SEARCH, "No games match your search") \
    /* Library screen */ \
    X(LIB_STORAGE_UNAVAILABLE, "Storage unavailable") \
    X(LIB_FILTER_ALL, "All Games") \
    X(LIB_FILTER_INSTALLED, "Installed") \
    X(LIB_FILTER_DEMOS, "Demos") \
    X(LIB_SEARCH_PLACEHOLDER, "Search games...") \
    X(LIB_FILTERS, "FILTERS") \
    X(LIB_SORT, "SORT") \
    X(LIB_SORT_TITLE_AZ, "Title (A-Z)") \
    X(LIB_PAGE_FMT, "Page %d / %d  \xE2\x80\xA2  %d games") \
    X(LIB_TITLE, "Game Library") \
    X(LIB_NO_DEMOS, "No demos installed") \
    X(LIB_NO_GAMES, "No games installed") \
    X(LIB_EMPTY_HINT, "Open PlayOS Store from Home to download games.") \
    X(LIB_SORTING_TOAST, "Library sorting") \
    X(LIB_GAME_NOT_FOUND, "Game not found") \
    /* Store screen */ \
    X(STORE_ONLY_ONE_SOURCE, "Only one store source") \
    X(STORE_OP_IN_PROGRESS, "Store operation in progress") \
    X(STORE_TITLE, "PlayOS Store") \
    X(STORE_SUBTITLE, "Browse and install games from your stores") \
    X(STORE_REFRESHING, "Refreshing...") \
    X(STORE_SOURCE_LINE_FMT, "<   %s  (%s)   >") \
    X(STORE_NO_SOURCES_HINT, "No store sources \xE2\x80\x94 Y to add") \
    X(STORE_REFRESH_FAILED_FMT, "Refresh failed: %s  (Y to retry in Sources)") \
    X(STORE_NO_SOURCES_TITLE, "No store sources configured") \
    X(STORE_NO_SOURCES_DETAIL, "Press A or Y to open Sources and add a store.") \
    X(STORE_LOADING, "Loading catalog...") \
    X(STORE_LOAD_FAILED, "Could not load store catalog") \
    X(STORE_FOOTER_RETRY, "A Retry   Y Sources   B Back") \
    X(STORE_EMPTY_CATALOG, "No games in this catalog yet") \
    X(STORE_FOOTER_REFRESH, "A Refresh   Y Sources") \
    X(STORE_FOOTER_LIST, "A Detail   B Back   X Downloads   Y Sources   L/R Switch Store") \
    X(STORE_INSTALLED_SUFFIX, "  \xE2\x80\xA2  Installed ")

enum shell_str_id {
#define SHELL_STR_ENUM(name, text) SHELL_STR_##name,
    SHELL_STRINGS(SHELL_STR_ENUM)
#undef SHELL_STR_ENUM
    SHELL_STR_COUNT
};

/* English table text (no pseudo expansion). */
const char *shell_str_en(enum shell_str_id id);

/* Active UI string: English unless the dev-only pseudo-locale is enabled.
 * Returns "" for an out-of-range id (never NULL). */
const char *shell_str(enum shell_str_id id);

/* Locale lookup with English fallback (NULL/""/unknown -> English). */
const char *shell_str_for_locale(const char *locale, enum shell_str_id id);
int  shell_strings_lang_valid(const char *lang);
int  shell_strings_set_locale(const char *lang);
const char *shell_strings_locale(void);

/* Dev-only pseudo-locale switch (PLAYOS_PSEUDO_LOCALE=1). */
int  shell_strings_pseudo_enabled(void);

#endif /* PLAYOS_SHELL_STRINGS_H */
