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
    X(STORE_INSTALLED_SUFFIX, "  \xE2\x80\xA2  Installed ") \
    X(DOWNLOAD_PAUSED, "Download paused") \
    X(COULD_NOT_PAUSE_DOWNLOAD, "Could not pause download") \
    X(DOWNLOAD_RESUMED, "Download resumed") \
    X(COULD_NOT_RESUME_DOWNLOAD, "Could not resume download") \
    X(DOWNLOAD_STOPPED, "Download stopped") \
    X(DOWNLOAD_QUEUED, "Download queued") \
    X(COULD_NOT_RETRY_DOWNLOAD, "Could not retry download") \
    X(DOWNLOAD_IS_ACTIVE, "Download is active") \
    X(DOWNLOAD_REMOVED, "Download removed") \
    X(SCREENSHOT_SAVED, "Screenshot saved") \
    X(SCREENSHOT_FAILED, "Screenshot failed") \
    X(PLAYOS_IS_UP_TO_DATE, "PlayOS is up to date") \
    X(UPDATE_AVAILABLE, "Update available") \
    X(UPDATE_ALREADY_DOWNLOADED, "Update already downloaded") \
    X(UPDATE_DOWNLOADED_READY_TO_APPLY, "Update downloaded - ready to apply") \
    X(UPDATE_READY_RESTART_TO_APPLY, "Update ready - restart to apply") \
    X(LINK_WITH_A_CODE, "Link with a code") \
    X(SCAN_THE_QR_CODE_WITH_YOUR_PHONE_CAMERA_AND_APPR, "Scan the QR code with your phone camera and approve in your browser.") \
    X(OR_ENTER_THIS_CODE_AT_THE_LINK, "Or enter this code at the link") \
    X(NO_TYPING_NEEDED_SCANNING_OPENS_THE_LINK_WITH_TH, "No typing needed - scanning opens the link with the code filled in.") \
    X(THIS_SCREEN_UPDATES_BY_ITSELF_ONCE_YOU_APPROVE, "This screen updates by itself once you approve.") \
    X(THIS_REMOVES_THE_ACCOUNT_FROM_THIS_PROFILE_AND_R, "This removes the account from this profile and revokes its refresh token.") \
    X(YOUR_SAVES_SETTINGS_AND_SCREENSHOTS_STAY_ON_THIS, "Your saves, settings and screenshots stay on this device.") \
    X(SIGN_IN_ON_THIS_DEVICE, "Sign in on this device") \
    X(ENTER_YOUR_PLAYOSUNIVERSE_PASSWORD_IT_IS_SENT_ON, "Enter your PlayOSUniverse password. It is sent once and never stored.") \
    X(ENTER_THE_EMAIL_ADDRESS_FOR_YOUR_PLAYOSUNIVERSE, "Enter the email address for your PlayOSUniverse account.") \
    X(EMAIL, "Email") \
    X(HYPHEN, "-") \
    X(PASSWORD, "Password") \
    X(USE_THE_ON_SCREEN_KEYBOARD_TO_ENTER_THIS_STEP, "Use the on-screen keyboard to enter this step.") \
    X(CHECKING_ACCOUNT_STATE, "Checking account state...") \
    X(PLAYOSUNIVERSE, "PlayOSUniverse") \
    X(ACCOUNT_CREATED_AND_LINKED, "Account created and linked") \
    X(CREATE_A_PLAYOSUNIVERSE_ACCOUNT, "Create a PlayOSUniverse account") \
    X(ON_DEVICE_REGISTRATION_NO_BROWSER_NEEDED, "On-device registration - no browser needed") \
    X(PLEASE_WAIT, "Please wait...") \
    X(SSH_ENABLED, "SSH enabled") \
    X(SSH_DISABLED, "SSH disabled") \
    X(DEVELOPER_COMPANION_ENABLED, "Developer companion enabled") \
    X(DEVELOPER_COMPANION_DISABLED, "Developer companion disabled") \
    X(RESTARTING_SSH, "Restarting SSH") \
    X(RESTARTING_DEVELOPER_COMPANION, "Restarting developer companion") \
    X(DEVELOPER_COMPANION, "Developer Companion") \
    X(DEV_IMAGE_SERVICES_AND_SHELL_ACCESS, "Dev-image services and shell access") \
    X(NO_DEVELOPER_SERVICES_PRESENT_ON_THIS_IMAGE, "No developer services present on this image") \
    X(EMPTY, "") \
    X(QUESTION, "?") \
    X(SCREENSHOTS_IN_IT_MOVE_BACK_TO_ALL_SCREENSHOTS, "Screenshots in it move back to All Screenshots.") \
    X(ALBUMS, "Albums") \
    X(MOVE_TO_ALBUM, "Move to Album") \
    X(SCREENSHOTS, "Screenshots") \
    X(ALL_SCREENSHOTS, "All Screenshots") \
    X(LEADERBOARDS, "Leaderboards") \
    X(INSTALLER_UNAVAILABLE_NO_TRUSTED_IPC, "Installer unavailable (no trusted IPC)") \
    X(REBOOTING, "Rebooting...") \
    X(CHEVRON, ">") \
    X(NO_LEADERBOARDS, "No leaderboards") \
    X(THIS_GAME_DOES_NOT_DEFINE_ANY_LEADERBOARDS, "This game does not define any leaderboards.") \
    X(NO_SCORES_YET_BE_THE_FIRST, "No scores yet - be the first!") \
    X(PENDING_SYNC, "Pending sync") \
    X(NO_LOCAL_SCORE_RECORDED_YET, "No local score recorded yet.") \
    X(LINK_YOUR_ACCOUNT_TO_SYNC_SCORES_AND_SEE_THE_GLO, "Link your account to sync scores and see the global board.") \
    X(SEARCH_UNAVAILABLE, "Search unavailable") \
    X(REMOVED_FROM_FAVORITES, "Removed from Favorites") \
    X(ADDED_TO_FAVORITES, "Added to Favorites") \
    X(MEDIA_SEARCH, "Media search") \
    X(AUDIO_HDR_CONFIGURATION, "Audio & HDR configuration") \
    X(MEDIA_ENTERTAINMENT, "MEDIA & ENTERTAINMENT") \
    X(RESTARTING_WI_FI, "Restarting Wi-Fi") \
    X(REMOTE_PLAY, "Remote Play") \
    X(CLOUD_REMOTE, "Cloud & Remote") \
    X(CURRENT_CONNECTION, "Current Connection") \
    X(WI_FI_RADIO, "Wi-Fi Radio") \
    X(USE_THE_ON_SCREEN_KEYBOARD, "Use the on-screen keyboard") \
    X(AVAILABLE_NETWORKS, "Available Networks") \
    X(DOWNLOAD_QUEUE, "Download Queue") \
    X(PROFILE_EDITING, "Profile editing") \
    X(ACCOUNT_DETAILS, "Account Details") \
    X(PRIVACY_CLOUD_SYNC, "Privacy & Cloud Sync") \
    X(SYSTEM_LOGS, "System logs") \
    X(NO_LOGS_AVAILABLE, "No logs available") \
    X(LOG_TAIL_LAST_8_KB, "Log tail (last 8 KB)") \
    X(ROLLBACK_FAILED, "Rollback failed") \
    X(ROLLING_BACK_REBOOTING, "Rolling back - rebooting") \
    X(CANNOT_OPEN_LOG, "Cannot open log") \
    X(RECOVERY_MODE, "Recovery Mode") \
    X(SYSTEM_RECOVERY_TOOLS, "System recovery tools") \
    X(TDP_PRESET_REFUSED_WHILE_HOT, "TDP preset refused while hot") \
    X(FONT_FILES_ARE_UNAVAILABLE, "Font files are unavailable") \
    X(IN_GAME_AUDIO_IS_CONTROLLED_BY_THE_GAME, "In-game audio is controlled by the game;") \
    X(THE_SHELL_DOES_NOT_MIX_OVER_A_RUNNING_TITLE, "the shell does not mix over a running title.") \
    X(THERMAL_LIMIT_PERFORMANCE_MAY_BE_REFUSED, "Thermal limit: performance may be refused") \
    X(DEVICE_PAIRED, "Device paired") \
    X(PRESS_X_AGAIN_TO_FORGET_DEVICE, "Press X again to forget device") \
    X(DEVICE_FORGOTTEN, "Device forgotten") \
    X(PUT_YOUR_DEVICE_IN_PAIRING_MODE, "Put your device in pairing mode") \
    X(LIVE_INPUT_DIAGNOSTIC_ANIMATIONS_KEEP_FULL_RATE, "Live input diagnostic; animations keep full rate.") \
    X(BLUETOOTH_DEVICES_ARE_MANAGED_IN_SETTINGS_BLUETO, "Bluetooth devices are managed in Settings -> Bluetooth.") \
    X(PALETTE, "Palette") \
    X(ACCENT, "Accent") \
    X(PLAYOS, "PLAYOS") \
    X(GAME_IS_NOT_INSTALLED, "Game is not installed") \
    X(ANOTHER_STORE_OPERATION_IS_IN_PROGRESS, "Another store operation is in progress") \
    X(STORE_DETAIL, "Store Detail") \
    X(A_SELECT_B_BACK_X_UNINSTALL, "A Select   B Back   X Uninstall") \
    X(A_SELECT_INSTALL_B_BACK, "A Select / Install   B Back") \
    X(UNINSTALL_GAME, "Uninstall game?") \
    X(DOWNLOAD_IS_IN_PROGRESS, "Download is in progress") \
    X(DOWNLOADS, "Downloads") \
    X(NO_DOWNLOADS, "No downloads") \
    X(GAMES_YOU_DOWNLOAD_OR_UPDATE_FROM_THE_STORE_APPE, "Games you download or update from the Store appear here.") \
    X(A_ACTIONS_B_BACK_X_CLEAR_COMPLETED, "A Actions   B Back   X Clear completed") \
    X(STORE_ADDED, "Store added") \
    X(STORE_REMOVED, "Store removed") \
    X(STORE_SOURCES, "Store Sources") \
    X(PRESS_X_TO_ADD_A_STORE_SOURCE, "Press X to add a store source.") \
    X(X_ADD_STORE_ID_NAME_CATALOG_URL_PUBLIC_KEY, "X   Add Store  (ID, Name, Catalog URL, Public key)") \
    X(A_SELECT_REFRESH_B_BACK_X_ADD_STORE_Y_REMOVE, "A Select + Refresh   B Back   X Add Store   Y Remove") \
    X(TYPING, "(typing...)") \
    X(REMOVE_LAST_STORE_SOURCE, "Remove last store source?") \
    X(REMOVE_STORE_SOURCE, "Remove store source?") \
    X(A_REMOVE_B_CANCEL, "A Remove   B Cancel") \
    X(UPDATE_CHECK_FAILED, "Update check failed") \
    X(UPDATE_CHECK_UNAVAILABLE, "Update check unavailable") \
    X(RESTART_TO_FINISH_THE_UPDATE, "Restart to finish the update") \
    X(ALREADY_APPLIED_RESTART_TO_FINISH, "Already applied - restart to finish") \
    X(NO_UPDATE_READY_TO_APPLY, "No update ready to apply") \
    X(NOT_AVAILABLE_IN_DESKTOP_SESSION, "Not available in desktop session") \
    X(NO_INSTALL_PAYLOAD_FOUND, "No install payload found") \
    X(CHECKING_FOR_INSTALL_PAYLOAD, "Checking for install payload...") \
    X(SUSPEND_UNAVAILABLE, "Suspend unavailable") \
    X(SYSTEM, "System") \
    X(UPDATES_DEVICE_AND_POWER, "Updates, device and power") \
    X(COULD_NOT_SAVE_THE_TIME_ZONE, "Could not save the time zone") \
    X(THAT_DATE_IS_NOT_VALID, "That date is not valid") \
    X(CLOCK_SET_MANUALLY, "Clock set manually") \
    X(COULD_NOT_SET_THE_CLOCK, "Could not set the clock") \
    X(TRUSTED_IPC_NOT_AVAILABLE, "Trusted IPC not available") \
    X(CLOCK_SYNCED, "Clock synced") \
    X(SYNC_FAILED, "Sync failed") \
    X(CLOCK_STATUS_TIME_ZONE_AND_MANUAL_SET, "Clock status, time zone and manual set") \
    X(TIME_ZONE, "Time zone") \
    X(THE_ZONE_CHANGES_THE_DISPLAYED_TIME_ONLY_THE_SYS, "The zone changes the displayed time only; the system clock stays UTC.") \
    X(NEW, "NEW") \
    X(ALL_GAMES, "All games") \
    X(USE_LEFT_RIGHT_TO_PICK_A_GAME_OR_A_TO_OPEN_THE_S, "Use Left/Right to pick a game, or A to open the selected game's trophies.") \
    X(NO_TROPHIES, "No trophies") \
    X(THIS_GAME_DOES_NOT_DEFINE_ANY_ACHIEVEMENTS, "This game does not define any achievements.") \
    X(PLAYOSUNIVERSE_ACHIEVEMENTS_AND_PROGRESS, "PlayOSUniverse achievements and progress") \
    X(NO_GAMES_WITH_TROPHIES_OR_LEADERBOARDS_YET, "No games with trophies or leaderboards yet.") \
    X(NO_ACHIEVEMENTS_DEFINED_FOR_THIS_GAME, "No achievements defined for this game.") \
    X(POWER, "POWER") \
    X(CONSOLE, "Console") \
    X(USER_OPTIONS, "USER OPTIONS") \
    X(NEW_USER, "NEW USER") \
    X(CHANGE_COLOUR, "CHANGE COLOUR") \
    X(DELETE_USER, "DELETE USER") \
    X(NO_STORE_SOURCE_CONFIGURED, "No store source configured") \
    X(ADD_A_STORE_SOURCE_FIRST, "Add a store source first") \
    X(THIS_GAME_IS_ALREADY_DOWNLOADING, "This game is already downloading") \
    X(DOWNLOAD_QUEUE_IS_FULL, "Download queue is full") \
    X(ADDED_TO_DOWNLOAD_QUEUE, "Added to download queue") \
    X(COULD_NOT_START_UNINSTALL, "Could not start uninstall") \
    X(COULD_NOT_LAUNCH_GAME, "Could not launch game") \
    X(LAUNCH_UNAVAILABLE, "Launch unavailable") \
    X(GAME_UPDATED, "Game updated") \
    X(GAME_INSTALLED, "Game installed") \
    X(GAME_UNINSTALLED, "Game uninstalled") \
    X(ELLIPSIS, "...") \
    X(UNAVAILABLE_FMT, "%s is not available yet") \
    X(THIS_FEATURE, "This feature") \
    X(NAV_GAMES, "Games") \
    X(NAV_MEDIA, "Media") \
    X(NAV_NETWORK, "Network")

/* Partial French locale overrides; missing ids fall back to English. */
#define SHELL_FR_STRINGS(X) \
    X(ON, "Activ\303\251") \
    X(OFF, "D\303\251sactiv\303\251") \
    X(UNKNOWN, "inconnu") \
    X(GUEST, "Invit\303\251") \
    X(NOT_AVAILABLE, "Indisponible") \
    X(ABOUT_TITLE, "\303\200 propos") \
    X(ABOUT_SUBTITLE, "Informations sur la version et l'appareil") \
    X(ABOUT_VERSION, "Version") \
    X(ABOUT_DEVICE, "Appareil") \
    X(ABOUT_OS, "Syst\303\250me") \
    X(ABOUT_KERNEL, "Noyau") \
    X(ABOUT_DATA_STORAGE, "Stockage des donn\303\251es") \
    X(STORAGE_TITLE, "Stockage") \
    X(STORAGE_SUBTITLE, "Stockage interne et microSD amovible") \
    X(STORAGE_ROW_INTERNAL, "Stockage interne") \
    X(STORAGE_ROW_CARD, "Carte") \
    X(STORAGE_ROW_FORMAT, "Format") \
    X(STORAGE_ROW_CAPACITY, "Capacit\303\251") \
    X(STORAGE_ROW_SAFE_EJECT, "\303\211jection s\303\251curis\303\251e") \
    X(HOME_STORE_LABEL, "BOUTIQUE PLAYOS") \
    X(HOME_LIBRARY_LABEL, "BIBLIOTH\303\210QUE DE JEUX")

enum shell_str_id {
#define SHELL_STR_ENUM(name, text) SHELL_STR_##name,
    SHELL_STRINGS(SHELL_STR_ENUM)
#undef SHELL_STR_ENUM
    SHELL_STR_COUNT
};

/* English table text (no pseudo expansion). */
const char *shell_str_en(enum shell_str_id id);

/* Active UI string: the active locale (English default) with the dev-only
 * pseudo-locale expansion when enabled. Returns "" for an out-of-range id. */
const char *shell_str(enum shell_str_id id);

/* Locale registry (P4-S5): en + partial fr. */
struct shell_lang_desc {
    const char *id;
    const char *label;
};
int shell_strings_lang_count(void);
const struct shell_lang_desc *shell_strings_lang_at(int index);

/* Locale lookup with English fallback (NULL/""/unknown -> English). */
const char *shell_str_for_locale(const char *locale, enum shell_str_id id);
int  shell_strings_lang_valid(const char *lang);
int  shell_strings_set_locale(const char *lang);
const char *shell_strings_locale(void);

/* Dev-only pseudo-locale switch (PLAYOS_PSEUDO_LOCALE=1). */
int  shell_strings_pseudo_enabled(void);

#endif /* PLAYOS_SHELL_STRINGS_H */
