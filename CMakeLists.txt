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
if(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(playos-shell PRIVATE -Wall -Wextra -Wno-unused-parameter)
endif()

# ── Installation ───────────────────────────────────────────────────────
include(GNUInstallDirs)
install(TARGETS playos-shell RUNTIME DESTINATION bin)
install(DIRECTORY assets/ DESTINATION share/playos-shell/assets
        FILES_MATCHING PATTERN "*.bmp" PATTERN "*.ttf" PATTERN "*.png"
                       PATTERN "*.svg" PATTERN "LICENSE" PATTERN "LICENSE-*.txt"
                       PATTERN "README")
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

    add_executable(test_library_view
        tests/test_library_view.c
        src/library_view.c)
    target_include_directories(test_library_view PRIVATE src)
    add_test(NAME library_view COMMAND test_library_view)

    add_executable(test_theme
        tests/test_theme.c
        src/ui_metrics.c
        src/json_util.c
    src/settings.c
    src/gallery_scan.c
    src/screen_gallery.c
        src/shell_theme.c
        src/shell_fonts.c)
    target_include_directories(test_theme PRIVATE
        src ${CMAKE_CURRENT_SOURCE_DIR}/include ${PLAYOS_INCLUDE_DIR}
        ${CMAKE_CURRENT_SOURCE_DIR}/external/raylib/src)
    target_compile_definitions(test_theme PRIVATE
        _POSIX_C_SOURCE=199309L _DEFAULT_SOURCE)
    target_compile_options(test_theme PRIVATE -ffunction-sections -fdata-sections)
    target_link_options(test_theme PRIVATE -Wl,--gc-sections)
    if(PLAYOS_STORE_LIB)
        target_link_libraries(test_theme PRIVATE ${PLAYOS_STORE_LIB})
    else()
        target_sources(test_theme PRIVATE ${PLAYOS_RUNTIME_DIR}/src/store.c)
    endif()
    add_test(NAME theme COMMAND test_theme)

    # Sprint 49: DST comes from tzdata, so assert two dates in one zone
    add_executable(test_timezone
        tests/test_timezone.c
        src/timezone.c)
    target_include_directories(test_timezone PRIVATE src)
    target_compile_definitions(test_timezone PRIVATE _POSIX_C_SOURCE=199309L _DEFAULT_SOURCE)
    target_compile_options(test_timezone PRIVATE -Wall -Wextra)
    add_test(NAME timezone COMMAND test_timezone)

    add_executable(test_settings
        tests/test_settings.c
        src/settings.c
        src/timezone.c
        src/json_util.c
        src/ui_metrics.c
    src/gallery_scan.c
    src/screen_gallery.c
        src/shell_theme.c
        src/shell_fonts.c
        src/icon_registry.c)
    target_include_directories(test_settings PRIVATE
        src ${CMAKE_CURRENT_SOURCE_DIR}/include ${PLAYOS_INCLUDE_DIR}
        ${PLAYOS_RUNTIME_DIR}/include
        ${CMAKE_CURRENT_SOURCE_DIR}/external/raylib/src)
    target_compile_definitions(test_settings PRIVATE
        _POSIX_C_SOURCE=199309L _DEFAULT_SOURCE)
    target_compile_options(test_settings PRIVATE -ffunction-sections -fdata-sections)
    target_link_options(test_settings PRIVATE -Wl,--gc-sections)
    target_link_libraries(test_settings PRIVATE ${PLAYOS_LIB})
    if(PLAYOS_STORE_LIB)
        target_link_libraries(test_settings PRIVATE ${PLAYOS_STORE_LIB})
    else()
        target_sources(test_settings PRIVATE ${PLAYOS_RUNTIME_DIR}/src/store.c)
    endif()
    add_test(NAME settings COMMAND test_settings)

    add_executable(test_gallery
        tests/test_gallery.c
        src/gallery_scan.c)
    target_include_directories(test_gallery PRIVATE src)
    add_test(NAME gallery COMMAND test_gallery)

    # Sprint 23.4: pure update-flow reducer, no raylib or IPC
    add_executable(test_update_flow
        tests/test_update_flow.c
        src/update_flow.c)
    target_include_directories(test_update_flow PRIVATE src)
    target_compile_options(test_update_flow PRIVATE -Wall -Wextra)
    add_test(NAME update_flow COMMAND test_update_flow)

    # Sprint 81: pure shell transition timing/easing state machine
    add_executable(test_transition
        tests/test_transition.c
        src/shell_transition.c)
    target_include_directories(test_transition PRIVATE src)
    target_compile_options(test_transition PRIVATE -Wall -Wextra)
    add_test(NAME transition COMMAND test_transition)

    add_executable(test_downloads
        tests/test_downloads.c
        src/downloads.c
        src/json_util.c)
    target_include_directories(test_downloads PRIVATE
        src ${PLAYOS_RUNTIME_DIR}/include)
    target_compile_options(test_downloads PRIVATE -Wall -Wextra)
    if(PLAYOS_STORE_LIB)
        target_link_libraries(test_downloads PRIVATE ${PLAYOS_STORE_LIB})
    else()
        target_sources(test_downloads PRIVATE ${PLAYOS_RUNTIME_DIR}/src/store.c)
    endif()
    add_test(NAME downloads COMMAND test_downloads)

    add_executable(test_store_model
        tests/test_store_model.c
        src/store_model.c
        src/downloads.c
        src/json_util.c)
    target_include_directories(test_store_model PRIVATE
        src ${CMAKE_CURRENT_SOURCE_DIR}/include ${PLAYOS_INCLUDE_DIR})
    target_compile_definitions(test_store_model PRIVATE
        _POSIX_C_SOURCE=199309L _DEFAULT_SOURCE)
    target_compile_options(test_store_model PRIVATE -Wall -Wextra)
    if(PLAYOS_STORE_LIB)
        target_link_libraries(test_store_model PRIVATE ${PLAYOS_STORE_LIB})
    else()
        target_sources(test_store_model PRIVATE ${PLAYOS_RUNTIME_DIR}/src/store.c)
    endif()
    add_test(NAME store_model COMMAND test_store_model)

    add_executable(test_store_icons
        tests/test_store_icons.c
        src/store_icon_model.c)
    target_include_directories(test_store_icons PRIVATE src)
    target_compile_options(test_store_icons PRIVATE -Wall -Wextra)
    add_test(NAME store_icons COMMAND test_store_icons)

    # Sprint 54: pure shader-source translator, no GL/raylib link dependency
    add_executable(test_shader_compat tests/test_shader_compat.c)
    target_include_directories(test_shader_compat PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/external/raylib/src)
    target_compile_options(test_shader_compat PRIVATE -Wall -Wextra)
    add_test(NAME shader_compat COMMAND test_shader_compat)

    add_executable(test_layout_math
        tests/test_layout_math.c
        src/layout_math.c)
    target_include_directories(test_layout_math PRIVATE src)
    target_compile_options(test_layout_math PRIVATE -Wall -Wextra)
    target_link_libraries(test_layout_math PRIVATE m)
    add_test(NAME layout_math COMMAND test_layout_math)

    add_executable(test_library_model
        tests/test_library_model.c
        src/library_model.c)
    target_include_directories(test_library_model PRIVATE src)
    target_compile_options(test_library_model PRIVATE -Wall -Wextra)
    add_test(NAME library_model COMMAND test_library_model)

    add_executable(test_json_util
        tests/test_json_util.c
        src/json_util.c)
    target_include_directories(test_json_util PRIVATE src)
    target_compile_options(test_json_util PRIVATE -Wall -Wextra)
    add_test(NAME json_util COMMAND test_json_util)

    add_executable(test_shell_state
        tests/test_shell_state.c
        src/shell_screen_state.c
        src/storage_model.c
        src/json_util.c)
    target_include_directories(test_shell_state PRIVATE
        src ${CMAKE_CURRENT_SOURCE_DIR}/include ${PLAYOS_INCLUDE_DIR})
    target_compile_options(test_shell_state PRIVATE -Wall -Wextra)
    add_test(NAME shell_state COMMAND test_shell_state)

    add_executable(test_home_model
        tests/test_home_model.c
        src/home_model.c)
    target_include_directories(test_home_model PRIVATE src)
    target_compile_options(test_home_model PRIVATE -Wall -Wextra)
    add_test(NAME home_model COMMAND test_home_model)

    add_executable(test_hud_model
        tests/test_hud_model.c
        src/hud_model.c)
    target_include_directories(test_hud_model PRIVATE
        src ${PLAYOS_INCLUDE_DIR})
    target_compile_options(test_hud_model PRIVATE -Wall -Wextra)
    add_test(NAME hud_model COMMAND test_hud_model)

    add_executable(test_icons
        tests/test_icons.c
        src/icon_registry.c
        src/shell_theme.c)
    target_include_directories(test_icons PRIVATE src)
    target_compile_definitions(test_icons PRIVATE
        PLAYOS_ICON_ASSET_DIR="${CMAKE_CURRENT_SOURCE_DIR}/assets/xmb/icons")
    target_compile_options(test_icons PRIVATE -Wall -Wextra)
    add_test(NAME icons COMMAND test_icons)

    add_executable(test_sdf_math
        tests/test_sdf_math.c
        src/sdf_math.c)
    target_include_directories(test_sdf_math PRIVATE src)
    target_compile_options(test_sdf_math PRIVATE -Wall -Wextra)
    target_link_libraries(test_sdf_math PRIVATE m)
    add_test(NAME sdf_math COMMAND test_sdf_math)

    add_executable(test_svg
        tests/test_svg.c
        src/shell_svg.c)
    target_include_directories(test_svg PRIVATE src)
    target_compile_definitions(test_svg PRIVATE
        PLAYOS_SVG_FIXTURE_DIR="${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures"
        PLAYOS_ICON_ASSET_DIR="${CMAKE_CURRENT_SOURCE_DIR}/assets/xmb/icons"
        PLAYOS_BOOT_LOGO_SVG="${CMAKE_CURRENT_SOURCE_DIR}/assets/xmb/boot/playos-logo.svg")
    target_compile_options(test_svg PRIVATE -Wall -Wextra)
    target_link_libraries(test_svg PRIVATE plutosvg)
    add_test(NAME svg COMMAND test_svg)

    # Sprint 135: session path-root overrides (PLAYOS_DATA_DIR/PLAYOS_RUNTIME_DIR)
    add_executable(test_shell_paths
        tests/test_shell_paths.c)
    target_include_directories(test_shell_paths PRIVATE src)
    target_compile_definitions(test_shell_paths PRIVATE
        _POSIX_C_SOURCE=200809L
        _DEFAULT_SOURCE)
    target_compile_options(test_shell_paths PRIVATE -Wall -Wextra)
    add_test(NAME shell_paths COMMAND test_shell_paths)

    add_test(NAME screen_wiring
             COMMAND bash ${CMAKE_CURRENT_SOURCE_DIR}/tools/check-screen-wiring.sh
                          ${CMAKE_CURRENT_SOURCE_DIR})

    add_executable(test_dev_model
        tests/test_dev_model.c
        src/dev_model.c)
    target_include_directories(test_dev_model PRIVATE src)
    target_compile_options(test_dev_model PRIVATE -Wall -Wextra)
    add_test(NAME dev_model COMMAND test_dev_model)

    add_executable(test_bt_model
        tests/test_bt_model.c
        src/bt_model.c
        src/json_util.c)
    target_include_directories(test_bt_model PRIVATE src)
    target_compile_options(test_bt_model PRIVATE -Wall -Wextra)
    add_test(NAME bt_model COMMAND test_bt_model)

    add_executable(test_storage_model
        tests/test_storage_model.c
        src/storage_model.c
        src/json_util.c)
    target_include_directories(test_storage_model PRIVATE src)
    target_compile_options(test_storage_model PRIVATE -Wall -Wextra)
    add_test(NAME storage_model COMMAND test_storage_model)

    add_executable(test_settings_hub
        tests/test_settings_hub.c
        src/settings_hub_model.c)
    target_include_directories(test_settings_hub PRIVATE src)
    target_compile_options(test_settings_hub PRIVATE -Wall -Wextra)
    add_test(NAME settings_hub COMMAND test_settings_hub)

    add_executable(test_cloud_models
        tests/test_cloud_models.c
        src/cloud_models.c
        src/cloud_worker.c
        src/json_util.c)
    target_include_directories(test_cloud_models PRIVATE src ${PLAYOS_INCLUDE_DIR})
    target_compile_options(test_cloud_models PRIVATE -Wall -Wextra)
    target_link_libraries(test_cloud_models PRIVATE Threads::Threads m)
    add_test(NAME cloud_models COMMAND test_cloud_models)

    add_executable(test_cloud_data
        tests/test_cloud_data.c
        src/cloud_data.c
        src/cloud_models.c
        src/cloud_seen.c
        src/json_util.c)
    target_include_directories(test_cloud_data PRIVATE
        src ${CMAKE_CURRENT_SOURCE_DIR}/include ${PLAYOS_INCLUDE_DIR}
        ${PLAYOS_RUNTIME_DIR}/include)
    target_compile_definitions(test_cloud_data PRIVATE
        _POSIX_C_SOURCE=199309L _DEFAULT_SOURCE)
    target_compile_options(test_cloud_data PRIVATE -Wall -Wextra)
    target_link_libraries(test_cloud_data PRIVATE
        ${PLAYOS_LIB} ${PLAYOS_STORE_LIB})
    if(NOT PLAYOS_STORE_LIB)
        target_sources(test_cloud_data PRIVATE ${PLAYOS_RUNTIME_DIR}/src/store.c)
    endif()
    add_test(NAME cloud_data COMMAND test_cloud_data)

    add_executable(test_cloud_worker
        tests/test_cloud_worker.c
        src/cloud_worker.c)
    target_include_directories(test_cloud_worker PRIVATE src)
    target_compile_definitions(test_cloud_worker PRIVATE
        _POSIX_C_SOURCE=199309L _DEFAULT_SOURCE)
    target_compile_options(test_cloud_worker PRIVATE -Wall -Wextra)
    target_link_libraries(test_cloud_worker PRIVATE Threads::Threads)
    add_test(NAME cloud_worker COMMAND test_cloud_worker)

    add_executable(test_perf_stats
        tests/test_perf_stats.c
        src/perf_stats.c)
    target_include_directories(test_perf_stats PRIVATE src)
    target_compile_definitions(test_perf_stats PRIVATE
        _POSIX_C_SOURCE=199309L _DEFAULT_SOURCE)
    target_compile_options(test_perf_stats PRIVATE -Wall -Wextra)
    add_test(NAME perf_stats COMMAND test_perf_stats)

    add_executable(test_account_qr
        tests/test_account_qr.c
        src/account_qr.c
        src/qr_codegen.c)
    target_include_directories(test_account_qr PRIVATE src)
    target_compile_definitions(test_account_qr PRIVATE
        _POSIX_C_SOURCE=200809L _DEFAULT_SOURCE)
    target_compile_options(test_account_qr PRIVATE -Wall -Wextra)
    add_test(NAME account_qr COMMAND test_account_qr)

    add_executable(test_shell_probe
        tests/test_shell_probe.c
        src/shell_probe.c
        src/io_util.c)
    target_include_directories(test_shell_probe PRIVATE src)
    target_compile_definitions(test_shell_probe PRIVATE
        _POSIX_C_SOURCE=199309L _DEFAULT_SOURCE)
    target_compile_options(test_shell_probe PRIVATE -Wall -Wextra)
    target_link_libraries(test_shell_probe PRIVATE Threads::Threads)
    add_test(NAME shell_probe COMMAND test_shell_probe)

    add_executable(test_fd_table
        tests/test_fd_table.c
        src/fd_table.c)
    target_include_directories(test_fd_table PRIVATE src)
    target_compile_definitions(test_fd_table PRIVATE
        _POSIX_C_SOURCE=200809L _DEFAULT_SOURCE)
    target_compile_options(test_fd_table PRIVATE -Wall -Wextra)
    add_test(NAME fd_table COMMAND test_fd_table)

    add_executable(test_render_math
        tests/test_render_math.c
        src/render_math.c)
    target_include_directories(test_render_math PRIVATE src)
    target_compile_definitions(test_render_math PRIVATE
        _POSIX_C_SOURCE=200809L _DEFAULT_SOURCE)
    target_compile_options(test_render_math PRIVATE -Wall -Wextra)
    add_test(NAME render_math COMMAND test_render_math)

    # P1-S5: pure hold-to-confirm timing model
    add_executable(test_hold_confirm
        tests/test_hold_confirm.c
        src/hold_confirm.c)
    target_include_directories(test_hold_confirm PRIVATE src)
    target_compile_definitions(test_hold_confirm PRIVATE
        _POSIX_C_SOURCE=200809L _DEFAULT_SOURCE)
    target_compile_options(test_hold_confirm PRIVATE -Wall -Wextra)
    add_test(NAME hold_confirm COMMAND test_hold_confirm)

    # Tests must actually assert: the Release flags carry -DNDEBUG, which turns
    # every assert() into a no-op and made the whole suite vacuous (S49).
    foreach(t test_library_view test_theme test_timezone test_settings test_gallery
              test_update_flow test_shader_compat test_layout_math
              test_library_model test_json_util test_shell_state test_home_model test_hud_model test_icons test_sdf_math test_svg test_perf_stats test_account_qr test_dev_model test_bt_model test_storage_model test_settings_hub test_cloud_models test_cloud_data test_cloud_worker test_shell_probe test_fd_table test_render_math test_hold_confirm)
        target_compile_options(${t} PRIVATE -UNDEBUG)
    endforeach()
endif()
