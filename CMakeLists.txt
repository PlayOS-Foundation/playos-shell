cmake_minimum_required(VERSION 3.18)
project(playos-shell
    VERSION 0.1.0
    DESCRIPTION "PlayOS controller-first shell (Wayland + EGL/GLES3)"
    LANGUAGES C
)

set(CMAKE_C_STANDARD 99)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)

# ── Find dependencies ──────────────────────────────────────────────────
find_package(PkgConfig REQUIRED)
find_package(Threads REQUIRED)

pkg_check_modules(WAYLAND_CLIENT wayland-client REQUIRED)
pkg_check_modules(WAYLAND_EGL    wayland-egl REQUIRED)
pkg_check_modules(EGL            egl REQUIRED)
pkg_check_modules(GLES2          glesv2 REQUIRED)

# libplayos (from playos-platform-api)
find_library(PLAYOS_LIB playos HINTS ${CMAKE_SYSROOT}/usr/lib)
if(NOT PLAYOS_LIB)
    message(FATAL_ERROR "libplayos not found — build playos-platform-api first")
endif()

# Find playos headers (should be alongside the library)
get_filename_component(PLAYOS_LIB_DIR "${PLAYOS_LIB}" DIRECTORY)
find_path(PLAYOS_INCLUDE_DIR playos/playos.h
    HINTS "${PLAYOS_LIB_DIR}/../include"
          "${CMAKE_PREFIX_PATH}/include"
    REQUIRED)

# ── Trusted IPC (playos-runtime) ───────────────────────────────────────
# libplayos-trusted wraps /run/playos/control.sock for game launch etc.
set(PLAYOS_RUNTIME_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../playos-runtime"
    CACHE PATH "Path to playos-runtime source tree")
include_directories(${PLAYOS_RUNTIME_DIR}/include)
find_library(PLAYOS_TRUSTED_LIB playos-trusted
    HINTS ${CMAKE_SYSROOT}/usr/lib
          ${PLAYOS_RUNTIME_DIR}/build)
if(NOT PLAYOS_TRUSTED_LIB)
    message(STATUS "libplayos-trusted not found — trusted IPC disabled")
    set(PLAYOS_SHELL_HAS_TRUSTED_IPC OFF)
else()
    message(STATUS "Found libplayos-trusted: ${PLAYOS_TRUSTED_LIB}")
    set(PLAYOS_SHELL_HAS_TRUSTED_IPC ON)
endif()

# Sprint 102: shared durable store
find_library(PLAYOS_STORE_LIB playos-store
    HINTS ${CMAKE_SYSROOT}/usr/lib
          ${PLAYOS_RUNTIME_DIR}/build)
if(NOT PLAYOS_STORE_LIB)
    message(STATUS "libplayos-store not found — building store from source")
    set(PLAYOS_STORE_LIB "")
endif()

# ── Wayland scanner for protocols ──────────────────────────────────────
find_program(WAYLAND_SCANNER wayland-scanner REQUIRED)

set(PROTOCOL_XML "${CMAKE_CURRENT_SOURCE_DIR}/protocols/playos-v1.xml")
set(GEN_DIR "${CMAKE_CURRENT_BINARY_DIR}/gen")
file(MAKE_DIRECTORY ${GEN_DIR})

# Also need xdg-shell client protocol
pkg_get_variable(WAYLAND_PROTOCOLS_DIR wayland-protocols pkgdatadir)
set(XDG_SHELL_XML "${WAYLAND_PROTOCOLS_DIR}/stable/xdg-shell/xdg-shell.xml")

# Generate client headers and code from playos-v1.xml
add_custom_command(
    OUTPUT ${GEN_DIR}/playos-v1-client-protocol.h ${GEN_DIR}/playos-v1-protocol.c
    COMMAND ${WAYLAND_SCANNER} client-header ${PROTOCOL_XML} ${GEN_DIR}/playos-v1-client-protocol.h
    COMMAND ${WAYLAND_SCANNER} private-code  ${PROTOCOL_XML} ${GEN_DIR}/playos-v1-protocol.c
    DEPENDS ${PROTOCOL_XML}
    COMMENT "Generating PlayOS Wayland client protocol"
)

# Generate xdg-shell client protocol
add_custom_command(
    OUTPUT ${GEN_DIR}/xdg-shell-client-protocol.h ${GEN_DIR}/xdg-shell-protocol.c
    COMMAND ${WAYLAND_SCANNER} client-header ${XDG_SHELL_XML} ${GEN_DIR}/xdg-shell-client-protocol.h
    COMMAND ${WAYLAND_SCANNER} private-code  ${XDG_SHELL_XML} ${GEN_DIR}/xdg-shell-protocol.c
    DEPENDS ${XDG_SHELL_XML}
    COMMENT "Generating xdg-shell client protocol"
)

# Generate wlr-screencopy client protocol (Sprint 14 full-output screenshots).
# The XML is vendored in protocols/ because wlroots does not install it.
set(SCREENCOPY_XML "${CMAKE_CURRENT_SOURCE_DIR}/protocols/wlr-screencopy-unstable-v1.xml")
add_custom_command(
    OUTPUT ${GEN_DIR}/wlr-screencopy-unstable-v1-client-protocol.h ${GEN_DIR}/wlr-screencopy-unstable-v1-protocol.c
    COMMAND ${WAYLAND_SCANNER} client-header ${SCREENCOPY_XML} ${GEN_DIR}/wlr-screencopy-unstable-v1-client-protocol.h
    COMMAND ${WAYLAND_SCANNER} private-code  ${SCREENCOPY_XML} ${GEN_DIR}/wlr-screencopy-unstable-v1-protocol.c
    DEPENDS ${SCREENCOPY_XML}
    COMMENT "Generating wlr-screencopy client protocol"
)

# Umbrella target so raylib and the shell can depend on the generated protocol
# bindings being available before their first compile step.
add_custom_target(playos-protocols
    DEPENDS
        ${GEN_DIR}/playos-v1-client-protocol.h
        ${GEN_DIR}/playos-v1-protocol.c
        ${GEN_DIR}/xdg-shell-client-protocol.h
        ${GEN_DIR}/xdg-shell-protocol.c
        ${GEN_DIR}/wlr-screencopy-unstable-v1-client-protocol.h
        ${GEN_DIR}/wlr-screencopy-unstable-v1-protocol.c)

# ── Raylib static library (required — the raw GLES2 renderer is retired) ──
set(PLAYOS_SHELL_USE_RAYLIB ON CACHE BOOL
    "Build with vendored Raylib 6.0 (custom PlayOS Wayland/EGL backend)")

if(NOT PLAYOS_SHELL_USE_RAYLIB)
    message(FATAL_ERROR
        "PLAYOS_SHELL_USE_RAYLIB=OFF is no longer supported — "
        "the raw EGL/GLES2 renderer was retired in Sprint 5.5")
endif()

if(NOT EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/external/raylib/src/rcore.c")
    message(FATAL_ERROR
        "Raylib source not found at external/raylib/src/ — "
        "vendor Raylib 6.0 (see versions.lock RAYLIB_COMMIT)")
endif()

# Select raylib's custom PlayOS platform backend before it configures
set(PLATFORM "PlayOS" CACHE STRING "raylib platform" FORCE)
set(OPENGL_VERSION "ES 3.0" CACHE STRING "raylib OpenGL version" FORCE)

add_subdirectory(external/raylib)

# ── Vendored SVG rasterizer (Sprint 76) ────────────────────────────────
# PlutoVG/PlutoSVG are MIT-licensed pure C sources, vendored flat (no
# submodules). PlutoVG upstream builds as C11; the shell itself stays C99.
add_library(plutovg STATIC
    external/plutovg/source/plutovg-blend.c
    external/plutovg/source/plutovg-canvas.c
    external/plutovg/source/plutovg-font.c
    external/plutovg/source/plutovg-matrix.c
    external/plutovg/source/plutovg-paint.c
    external/plutovg/source/plutovg-path.c
    external/plutovg/source/plutovg-rasterize.c
    external/plutovg/source/plutovg-surface.c
    external/plutovg/source/plutovg-ft-math.c
    external/plutovg/source/plutovg-ft-raster.c
    external/plutovg/source/plutovg-ft-stroker.c)
set_target_properties(plutovg PROPERTIES
    C_STANDARD 11
    C_STANDARD_REQUIRED ON
    C_EXTENSIONS OFF)
target_include_directories(plutovg
    PUBLIC external/plutovg/include
    PRIVATE external/plutovg/source)
target_compile_definitions(plutovg
    PRIVATE PLUTOVG_BUILD PLUTOVG_DISABLE_IMAGE_WRITE
            PLUTOVG_DISABLE_FONT_FACE_CACHE_LOAD
    PUBLIC PLUTOVG_BUILD_STATIC)
target_link_libraries(plutovg PRIVATE m)

add_library(plutosvg STATIC
    external/plutosvg/source/plutosvg.c)
set_target_properties(plutosvg PROPERTIES
    C_STANDARD 99
    C_STANDARD_REQUIRED ON
    C_EXTENSIONS OFF)
target_include_directories(plutosvg PUBLIC external/plutosvg/source)
target_compile_definitions(plutosvg
    PRIVATE PLUTOSVG_BUILD
    PUBLIC PLUTOSVG_BUILD_STATIC)
target_link_libraries(plutosvg PUBLIC plutovg PRIVATE m)

# rcore_playos.c is compiled into raylib and owns the Wayland/EGL
# protocol usage, so the generated protocol bindings belong to raylib.
target_include_directories(raylib PRIVATE ${GEN_DIR})
target_sources(raylib PRIVATE
    ${GEN_DIR}/playos-v1-protocol.c
    ${GEN_DIR}/xdg-shell-protocol.c)
add_dependencies(raylib playos-protocols)

# rcore_playos.c translates the PlayOS controller snapshot (from the platform
# input API) into raylib's gamepad subsystem, so it needs the playos headers
# and links libplayos (shared libraylib resolves playos_input_get_controller_state).
target_include_directories(raylib PRIVATE ${PLAYOS_INCLUDE_DIR})
target_link_libraries(raylib PRIVATE ${PLAYOS_LIB})

set(RAYLIB_LIB raylib)

# ── Shell source files ─────────────────────────────────────────────────
set(SHELL_SOURCES
    src/main.c
    src/input.c
    src/gamepad_db.c
    src/screen_home.c
    src/home_model.c
    src/json_util.c
    src/shell_screen_state.c
    src/io_util.c
    src/fd_table.c
    src/input_script.c
    src/shell_probe.c
    src/shell_probes.c
    src/library_model.c
    src/library_live.c
    src/cover_registry.c
    src/screen_library_view.c
    src/shell_background.c
    src/library_view.c
    src/ui_metrics.c
    src/settings.c
    src/gallery_scan.c
    src/screen_gallery.c
    src/shell_theme.c
    src/screen_library.c
    src/screen_game_detail.c
    src/screen_settings.c
    src/screen_system.c
    src/screen_system_view.c
    src/update_flow.c
    src/downloads.c
    src/downloads_ui.c
    src/store_model.c
    src/store_backend.c
    src/store_runtime.c
    src/store_ui.c
    src/store_icon_model.c
    src/store_icon_cache.c
    src/screen_about.c
    src/dev_model.c
    src/bt_model.c
    src/storage_model.c
    src/screen_storage.c
    src/settings_hub_model.c
    src/screen_developer.c
    src/screen_account.c
    src/account_qr.c
    src/qr_codegen.c
    src/screen_account_register.c
    src/cloud_models.c
    src/cloud_data.c
    src/cloud_worker.c
    src/cloud_seen.c
    src/cloud_ui.c
    src/screen_trophies.c
    src/screen_leaderboard.c
    src/screen_time.c
    src/timezone.c
    src/screen_network.c
    src/screen_network_view.c
    src/screen_recovery.c
    src/screen_installer.c
    src/screen_users.c
    src/screen_splash.c
    src/screen_store.c
    src/screen_store_detail.c
    src/screen_store_sources.c
    src/screen_store_downloads.c
    src/screen_profile.c
    src/screen_media.c
    src/shell_fonts.c
    src/shell_transition.c
    src/render_util.c
    src/render_math.c
    src/sdf_math.c
    src/shell_svg.c
    src/xmb_ui.c
    src/layout_math.c
    src/hold_confirm.c
    src/motion.c
    src/time_policy.c
    src/shell_strings.c
    src/shell_screens.c
    src/installer_model.c
    src/user_name.c
    src/system_model.c
    src/hud_model.c
    src/shell_hud.c
    src/shell_bar.c
    src/shell_effects.c
    src/shell_icons.c
    src/ui_chrome.c
    src/icon_registry.c
    src/screencopy.c
    src/perf_stats.c
    ${GEN_DIR}/wlr-screencopy-unstable-v1-protocol.c
)

add_executable(playos-shell ${SHELL_SOURCES})
add_dependencies(playos-shell playos-protocols)

target_include_directories(playos-shell PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/include
    ${CMAKE_CURRENT_SOURCE_DIR}/src
    ${GEN_DIR}
    ${PLAYOS_INCLUDE_DIR}
    ${WAYLAND_CLIENT_INCLUDE_DIRS}
    ${WAYLAND_EGL_INCLUDE_DIRS}
    ${EGL_INCLUDE_DIRS}
    ${GLES2_INCLUDE_DIRS}
)

# Add trusted IPC include path if available
if(PLAYOS_SHELL_HAS_TRUSTED_IPC)
    target_include_directories(playos-shell PRIVATE
        ${PLAYOS_RUNTIME_DIR}/include)
endif()
target_include_directories(playos-shell PRIVATE
    ${PLAYOS_RUNTIME_DIR}/include)

target_link_directories(playos-shell PRIVATE
    ${WAYLAND_CLIENT_LIBRARY_DIRS}
    ${WAYLAND_EGL_LIBRARY_DIRS}
    ${EGL_LIBRARY_DIRS}
    ${GLES2_LIBRARY_DIRS}
)

target_link_libraries(playos-shell PRIVATE
    ${WAYLAND_CLIENT_LIBRARIES}
    ${WAYLAND_EGL_LIBRARIES}
    ${EGL_LIBRARIES}
    ${GLES2_LIBRARIES}
    ${PLAYOS_LIB}
    Threads::Threads
    m
)
target_link_libraries(playos-shell PRIVATE ${RAYLIB_LIB} plutosvg)

# Conditionally enable trusted IPC
if(PLAYOS_SHELL_HAS_TRUSTED_IPC)
    target_link_libraries(playos-shell PRIVATE ${PLAYOS_TRUSTED_LIB})
    target_compile_definitions(playos-shell PRIVATE PLAYOS_TRUSTED_IPC)
endif()
if(PLAYOS_STORE_LIB)
    target_link_libraries(playos-shell PRIVATE ${PLAYOS_STORE_LIB})
else()
    target_sources(playos-shell PRIVATE ${PLAYOS_RUNTIME_DIR}/src/store.c)
endif()

target_compile_definitions(playos-shell PRIVATE
    _POSIX_C_SOURCE=199309L
    _DEFAULT_SOURCE
)

# ── Compiler flags ─────────────────────────────────────────────────────
option(PLAYOS_WERROR "Treat shell and host-test warnings as errors" OFF)
option(PLAYOS_SANITIZE "Build shell and host tests with ASan+UBSan" OFF)
if(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(playos-shell PRIVATE -Wall -Wextra)
    if(PLAYOS_WERROR)
        target_compile_options(playos-shell PRIVATE -Werror)
    endif()
endif()
if(PLAYOS_SANITIZE)
    target_compile_options(playos-shell PRIVATE
        -fsanitize=address,undefined -fno-omit-frame-pointer)
    target_link_options(playos-shell PRIVATE -fsanitize=address,undefined)
endif()

# ── Installation ───────────────────────────────────────────────────────
include(GNUInstallDirs)
install(TARGETS playos-shell RUNTIME DESTINATION bin)
install(FILES LICENSE NOTICE THIRD_PARTY_NOTICES.md
        DESTINATION share/playos-shell)
install(DIRECTORY assets/ DESTINATION share/playos-shell/assets
        FILES_MATCHING PATTERN "*.bmp" PATTERN "*.ttf" PATTERN "*.png"
                       PATTERN "*.svg" PATTERN "LICENSE" PATTERN "LICENSE-*.txt"
                       PATTERN "README" PATTERN "README.md")
install(FILES external/plutovg/LICENSE
              DESTINATION share/playos-shell/assets/licenses
              RENAME LICENSE-plutovg.txt)
install(FILES external/plutovg/source/FTL.TXT
              DESTINATION share/playos-shell/assets/licenses
              RENAME LICENSE-plutovg-freetype.txt)
install(FILES external/plutosvg/LICENSE
              DESTINATION share/playos-shell/assets/licenses
              RENAME LICENSE-plutosvg.txt)

option(BUILD_TESTS "Build host tests" OFF)
if(BUILD_TESTS)
    enable_testing()

    # Tests must actually assert: Release flags carry -DNDEBUG, which turns
    # every assert() into a no-op and made the suite vacuous (S49). Every
    # executable test goes through this helper so -UNDEBUG (plus -Werror /
    # sanitizers when enabled) applies automatically.
    function(add_shell_test name)
        cmake_parse_arguments(ARG "" ""
            "SOURCES;INCLUDES;DEFINES;LIBS;OPTIONS;LINK_OPTIONS" ${ARGN})
        if(NOT ARG_SOURCES)
            message(FATAL_ERROR "add_shell_test(${name}): SOURCES required")
        endif()
        add_executable(test_${name} ${ARG_SOURCES})
        target_include_directories(test_${name} PRIVATE src)
        if(ARG_INCLUDES)
            target_include_directories(test_${name} PRIVATE ${ARG_INCLUDES})
        endif()
        if(ARG_DEFINES)
            target_compile_definitions(test_${name} PRIVATE ${ARG_DEFINES})
        endif()
        target_compile_options(test_${name} PRIVATE -Wall -Wextra -UNDEBUG)
        if(PLAYOS_WERROR)
            target_compile_options(test_${name} PRIVATE -Werror)
        endif()
        if(PLAYOS_SANITIZE)
            target_compile_options(test_${name} PRIVATE
                -fsanitize=address,undefined -fno-omit-frame-pointer)
            target_link_options(test_${name} PRIVATE
                -fsanitize=address,undefined)
        endif()
        if(ARG_OPTIONS)
            target_compile_options(test_${name} PRIVATE ${ARG_OPTIONS})
        endif()
        if(ARG_LINK_OPTIONS)
            target_link_options(test_${name} PRIVATE ${ARG_LINK_OPTIONS})
        endif()
        if(ARG_LIBS)
            target_link_libraries(test_${name} PRIVATE ${ARG_LIBS})
        endif()
        add_test(NAME ${name} COMMAND test_${name})
    endfunction()

    if(PLAYOS_STORE_LIB)
        set(PLAYOS_STORE_TEST_LIBS ${PLAYOS_STORE_LIB})
        set(PLAYOS_STORE_TEST_SOURCES)
    else()
        set(PLAYOS_STORE_TEST_LIBS)
        set(PLAYOS_STORE_TEST_SOURCES ${PLAYOS_RUNTIME_DIR}/src/store.c)
    endif()

    add_shell_test(library_view
        SOURCES tests/test_library_view.c src/library_view.c)

    add_shell_test(theme
        SOURCES
            tests/test_theme.c
            src/ui_metrics.c
            src/json_util.c
            src/settings.c
            src/gallery_scan.c
            src/screen_gallery.c
            src/shell_theme.c
            src/shell_fonts.c
            src/shell_strings.c
            ${PLAYOS_STORE_TEST_SOURCES}
        INCLUDES
            ${CMAKE_CURRENT_SOURCE_DIR}/include ${PLAYOS_INCLUDE_DIR}
            ${CMAKE_CURRENT_SOURCE_DIR}/external/raylib/src
        DEFINES _POSIX_C_SOURCE=199309L _DEFAULT_SOURCE
        LIBS ${PLAYOS_STORE_TEST_LIBS} m
        OPTIONS -ffunction-sections -fdata-sections
        LINK_OPTIONS -Wl,--gc-sections)

    # Sprint 49: DST comes from tzdata, so assert two dates in one zone
    add_shell_test(timezone
        SOURCES tests/test_timezone.c src/timezone.c
        DEFINES _POSIX_C_SOURCE=199309L _DEFAULT_SOURCE)

    add_shell_test(settings
        SOURCES
            tests/test_settings.c
            src/settings.c
            src/timezone.c
            src/json_util.c
            src/ui_metrics.c
            src/gallery_scan.c
            src/screen_gallery.c
            src/shell_theme.c
            src/shell_fonts.c
            src/shell_strings.c
            src/icon_registry.c
            ${PLAYOS_STORE_TEST_SOURCES}
        INCLUDES
            ${CMAKE_CURRENT_SOURCE_DIR}/include ${PLAYOS_INCLUDE_DIR}
            ${PLAYOS_RUNTIME_DIR}/include
            ${CMAKE_CURRENT_SOURCE_DIR}/external/raylib/src
        DEFINES _POSIX_C_SOURCE=199309L _DEFAULT_SOURCE
        LIBS ${PLAYOS_LIB} ${PLAYOS_STORE_TEST_LIBS} m
        OPTIONS -ffunction-sections -fdata-sections
        LINK_OPTIONS -Wl,--gc-sections)

    add_shell_test(gallery
        SOURCES tests/test_gallery.c src/gallery_scan.c)

    # Sprint 23.4: pure update-flow reducer, no raylib or IPC
    add_shell_test(update_flow
        SOURCES tests/test_update_flow.c src/update_flow.c)

    # Sprint 81: pure shell transition timing/easing state machine
    add_shell_test(transition
        SOURCES tests/test_transition.c src/shell_transition.c)

    add_shell_test(downloads
        SOURCES
            tests/test_downloads.c
            src/downloads.c
            src/json_util.c
            ${PLAYOS_STORE_TEST_SOURCES}
        INCLUDES ${PLAYOS_INCLUDE_DIR} ${PLAYOS_RUNTIME_DIR}/include
        LIBS ${PLAYOS_LIB} ${PLAYOS_STORE_TEST_LIBS})

    add_shell_test(store_model
        SOURCES
            tests/test_store_model.c
            src/store_model.c
            src/downloads.c
            src/json_util.c
            ${PLAYOS_STORE_TEST_SOURCES}
        INCLUDES ${CMAKE_CURRENT_SOURCE_DIR}/include ${PLAYOS_INCLUDE_DIR}
        DEFINES _POSIX_C_SOURCE=199309L _DEFAULT_SOURCE
        LIBS ${PLAYOS_LIB} ${PLAYOS_STORE_TEST_LIBS})

    add_shell_test(store_icons
        SOURCES tests/test_store_icons.c src/store_icon_model.c)

    # Sprint 54: pure shader-source translator, no GL/raylib link dependency
    add_shell_test(shader_compat
        SOURCES tests/test_shader_compat.c
        INCLUDES ${CMAKE_CURRENT_SOURCE_DIR}/external/raylib/src)

    add_shell_test(layout_math
        SOURCES tests/test_layout_math.c src/layout_math.c
        LIBS m)

    add_shell_test(library_model
        SOURCES tests/test_library_model.c src/library_model.c)

    add_shell_test(json_util
        SOURCES tests/test_json_util.c src/json_util.c)

    add_shell_test(shell_state
        SOURCES
            tests/test_shell_state.c
            src/shell_screen_state.c
            src/storage_model.c
            src/shell_strings.c
            src/json_util.c
        INCLUDES ${CMAKE_CURRENT_SOURCE_DIR}/include ${PLAYOS_INCLUDE_DIR})

    add_shell_test(home_model
        SOURCES tests/test_home_model.c src/home_model.c)

    add_shell_test(hud_model
        SOURCES tests/test_hud_model.c src/hud_model.c
        INCLUDES ${PLAYOS_INCLUDE_DIR})

    add_shell_test(icons
        SOURCES tests/test_icons.c src/icon_registry.c src/shell_theme.c
        DEFINES PLAYOS_ICON_ASSET_DIR="${CMAKE_CURRENT_SOURCE_DIR}/assets/xmb/icons")

    add_shell_test(sdf_math
        SOURCES tests/test_sdf_math.c src/sdf_math.c
        LIBS m)

    add_shell_test(svg
        SOURCES tests/test_svg.c src/shell_svg.c
        DEFINES
            PLAYOS_SVG_FIXTURE_DIR="${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures"
            PLAYOS_ICON_ASSET_DIR="${CMAKE_CURRENT_SOURCE_DIR}/assets/xmb/icons"
            PLAYOS_BOOT_LOGO_SVG="${CMAKE_CURRENT_SOURCE_DIR}/assets/xmb/boot/playos-logo.svg"
        LIBS plutosvg)

    # Sprint 135: session path-root overrides (PLAYOS_DATA_DIR/PLAYOS_RUNTIME_DIR)
    add_shell_test(shell_paths
        SOURCES tests/test_shell_paths.c
        DEFINES _POSIX_C_SOURCE=200809L _DEFAULT_SOURCE)

    add_test(NAME screen_wiring
             COMMAND bash ${CMAKE_CURRENT_SOURCE_DIR}/tools/check-screen-wiring.sh
                          ${CMAKE_CURRENT_SOURCE_DIR})

    add_shell_test(dev_model
        SOURCES tests/test_dev_model.c src/dev_model.c)

    add_shell_test(bt_model
        SOURCES tests/test_bt_model.c src/bt_model.c src/json_util.c)

    add_shell_test(storage_model
        SOURCES tests/test_storage_model.c src/storage_model.c src/json_util.c
                src/shell_strings.c)

    add_shell_test(settings_hub
        SOURCES tests/test_settings_hub.c src/settings_hub_model.c)

    add_shell_test(cloud_models
        SOURCES
            tests/test_cloud_models.c
            src/cloud_models.c
            src/cloud_worker.c
            src/json_util.c
        INCLUDES ${PLAYOS_INCLUDE_DIR}
        LIBS Threads::Threads m)

    add_shell_test(cloud_data
        SOURCES
            tests/test_cloud_data.c
            src/cloud_data.c
            src/cloud_models.c
            src/cloud_seen.c
            src/json_util.c
            ${PLAYOS_STORE_TEST_SOURCES}
        INCLUDES
            ${CMAKE_CURRENT_SOURCE_DIR}/include ${PLAYOS_INCLUDE_DIR}
            ${PLAYOS_RUNTIME_DIR}/include
        DEFINES _POSIX_C_SOURCE=199309L _DEFAULT_SOURCE
        LIBS ${PLAYOS_LIB} ${PLAYOS_STORE_TEST_LIBS})

    add_shell_test(cloud_worker
        SOURCES tests/test_cloud_worker.c src/cloud_worker.c
        DEFINES _POSIX_C_SOURCE=199309L _DEFAULT_SOURCE
        LIBS Threads::Threads)

    add_shell_test(perf_stats
        SOURCES tests/test_perf_stats.c src/perf_stats.c
        DEFINES _POSIX_C_SOURCE=199309L _DEFAULT_SOURCE)

    add_shell_test(account_qr
        SOURCES tests/test_account_qr.c src/account_qr.c src/qr_codegen.c
        DEFINES _POSIX_C_SOURCE=200809L _DEFAULT_SOURCE)

    add_shell_test(shell_probe
        SOURCES tests/test_shell_probe.c src/shell_probe.c src/io_util.c
        DEFINES _POSIX_C_SOURCE=199309L _DEFAULT_SOURCE
        LIBS Threads::Threads)

    add_shell_test(fd_table
        SOURCES tests/test_fd_table.c src/fd_table.c
        DEFINES _POSIX_C_SOURCE=200809L _DEFAULT_SOURCE)

    add_shell_test(render_math
        SOURCES tests/test_render_math.c src/render_math.c
        DEFINES _POSIX_C_SOURCE=200809L _DEFAULT_SOURCE)

    # P1-S5: pure hold-to-confirm timing model
    add_shell_test(hold_confirm
        SOURCES tests/test_hold_confirm.c src/hold_confirm.c
        DEFINES _POSIX_C_SOURCE=200809L _DEFAULT_SOURCE)

    # P2-S3: pure motion-easing helper (reduce-motion aware)
    add_shell_test(motion
        SOURCES tests/test_motion.c src/motion.c
        LIBS m)

    # P3-S4: pure suspend/resume clock policy helper
    add_shell_test(time_policy
        SOURCES tests/test_time_policy.c src/time_policy.c
        LIBS m)

    # P3-S5: localization string seam (lookup/fallback/pseudo/codepoints)
    add_shell_test(strings
        SOURCES tests/test_strings.c src/shell_strings.c)

    # P2-S4: pure screen registry metadata (expands shell_screens.def)
    add_shell_test(screen_registry
        SOURCES tests/test_screen_registry.c
        INCLUDES ${CMAKE_CURRENT_SOURCE_DIR}/include ${PLAYOS_INCLUDE_DIR})

    # P3-S1: pure installer/user/system models
    add_shell_test(installer_model
        SOURCES tests/test_installer_model.c src/installer_model.c
                src/shell_strings.c)
    add_shell_test(user_name
        SOURCES tests/test_user_name.c src/user_name.c)
    add_shell_test(system_model
        SOURCES tests/test_system_model.c src/system_model.c
                src/shell_strings.c)

    # P4-S4: dev-only scripted input parser/scheduler
    add_shell_test(input_script
        SOURCES tests/test_input_script.c src/input_script.c
        INCLUDES ${CMAKE_CURRENT_SOURCE_DIR}/include ${PLAYOS_INCLUDE_DIR}
        DEFINES _POSIX_C_SOURCE=200809L _DEFAULT_SOURCE)
endif()
