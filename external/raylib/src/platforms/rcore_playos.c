/**********************************************************************************************
*
*   rcore_playos - PlayOS Shell platform backend (Wayland + EGL/GLES2 or GLES3)
*
*   PLATFORM: PLATFORM_PLAYOS
*       - Native Wayland client backend for the PlayOS shell
*       - Owns: fullscreen xdg_toplevel, wl_egl_window, EGL/GLES2/GLES3 context,
*         and eglSwapBuffers (no wl_surface_frame pacing — see SwapScreenBuffer)
*
*   NOTES:
*       - Keyboard/mouse input is intentionally NOT handled here. The PlayOS
*         shell keeps direct evdev ownership (src/input.c) so SYSTEM/QUICK_MENU
*         reserved buttons survive. PollInputEvents() only resets raylib's
*         keyboard state so it never interferes.
*       - Gamepad input IS handled here: PollInputEvents() pulls the
*         controller snapshot from the PlayOS platform input API
*         (playos_input_get_controller_state), which owns evdev discovery and
*         decoding and already strips reserved buttons, then translates it
*         into raylib's CORE.Input.Gamepad.* subsystem.
*       - playos_manager_v1 is bound during registry discovery and exposed
*         through platform_get_playos_manager() so main.c can perform the
*         trusted shell registration exactly as before.
*
*   LICENSE: zlib/libpng
*
*   Copyright (c) 2013-2026 Ramon Santamaria (@raysan5) and contributors
*   Copyright (c) 2025 PlayOS Foundation
*
*   This software is provided "as-is", without any express or implied warranty. In no event
*   will the authors be held liable for any damages arising from the use of this software.
*
*   Permission is granted to anyone to use this software for any purpose, including commercial
*   applications, and to alter it and redistribute it freely, subject to the following restrictions:
*
*     1. The origin of this software must not be misrepresented; you must not claim that you
*     wrote the original software. If you use this software in a product, an acknowledgment
*     in the product documentation would be appreciated but is not required.
*
*     2. Altered source versions must be plainly marked as such, and must not be misrepresented
*     as being the original software.
*
*     3. This notice may not be removed or altered from any source distribution.
*
**********************************************************************************************/

#include <stdlib.h>         // Required for: getenv()
#include <string.h>         // Required for: strcmp()
#include <errno.h>          // Required for: EINTR
#include <poll.h>           // Required for: poll()
#include <time.h>           // Required for: clock_gettime(), clock_nanosleep()

#include <wayland-client.h> // Wayland client library
#include <wayland-egl.h>    // Wayland EGL window (wl_egl_window)

// In the GL43 build, rlgl.h includes GLAD's bundled khrplatform before EGL, which
// claims the __khrplatform_h_ guard but omits KHRONOS_APIENTRY. Provide it so
// EGL/egl.h's EGLAPIENTRY/EGLAPIENTRYP macros expand correctly.
#if defined(GRAPHICS_API_OPENGL_43) && !defined(KHRONOS_APIENTRY)
    #if defined(_WIN32) && !defined(__SCITECH_SNAP__)
        #define KHRONOS_APIENTRY __stdcall
    #else
        #define KHRONOS_APIENTRY
    #endif
#endif

#include <EGL/egl.h>        // EGL library
#if defined(GRAPHICS_API_OPENGL_43)
    // GL types and gl* macros are provided by rlgl.h's GLAD include in this translation unit.
    // Do not include GLES/GL headers here — they conflict with GLAD.
#elif defined(GRAPHICS_API_OPENGL_ES3)
    #include <GLES3/gl3.h>  // OpenGL ES 3.0 library
#else
    #include <GLES2/gl2.h>  // OpenGL ES 2.0 library
#endif

#include "xdg-shell-client-protocol.h"
#include "playos-v1-client-protocol.h"

#include "playos/playos_input.h"   // PlayOS logical controller state

// Ensure EGL_OPENGL_ES3_BIT is defined (older EGL headers may omit it)
#ifndef EGL_OPENGL_ES3_BIT
    #define EGL_OPENGL_ES3_BIT 0x40
#endif

//----------------------------------------------------------------------------------
// Types and Structures Definition
//----------------------------------------------------------------------------------
typedef struct {
    struct wl_display       *wl_display;
    struct wl_registry      *registry;
    struct wl_compositor    *compositor;
    struct xdg_wm_base      *xdg_wm_base;
    struct wl_surface       *wl_surface;
    struct xdg_surface      *xdg_surface;
    struct xdg_toplevel     *xdg_toplevel;
    struct wl_egl_window    *egl_window;
    struct playos_manager_v1 *playos_manager;
    struct playos_overlay_v1  *playos_overlay;
    struct playos_text_v1     *playos_text;   // text-entry (OSK) transport, S17

    EGLDisplay egl_display;
    EGLSurface egl_surface;
    EGLContext egl_context;
    EGLConfig  egl_config;

    bool configured;
    int  pending_width;
    int  pending_height;

    // Optional frame-callback pacing (opt-in; the shell enables 60 fps).
    // Other PlayOS raylib clients keep the unpaced eglSwapBuffers behaviour.
    struct wl_callback *frame_cb;
    bool   frame_cb_done;
    bool   pacing_enabled;
    double pacing_interval;
    double pacing_deadline;
} PlatformData;

//----------------------------------------------------------------------------------
// Global Variables Definition
//----------------------------------------------------------------------------------
extern CoreData CORE;                   // Global CORE state context

static PlatformData platform = { 0 };   // Platform specific data

//----------------------------------------------------------------------------------
// Module Internal Functions Declaration
//----------------------------------------------------------------------------------
int InitPlatform(void);          // Initialize platform (graphics, inputs and more)
void ClosePlatform(void);        // Close platform

static void platform_set_render_size(int width, int height);   // Update raylib render/viewport state on (re)configure
static int  playos_wayland_connect(void);                      // Connect to Wayland display + bind globals (no surface)

//----------------------------------------------------------------------------------
// Module Functions Declaration
//----------------------------------------------------------------------------------
// NOTE: Functions declaration is provided by raylib.h

//----------------------------------------------------------------------------------
// Static helpers
//----------------------------------------------------------------------------------

//----------------------------------------------------------------------------------
// Text entry / OSK transport (Sprint 17, ADR-0013)
//----------------------------------------------------------------------------------
// libplayos exposes playos_input_request_text()/poll_text() and reaches this
// transport through weak hooks (defined strong, below). The events arrive on
// this same Wayland connection and default queue that the frame pump already
// dispatches, so no second connection or read loop is needed.
//
// raylib builds with C_VISIBILITY_PRESET hidden, so the hooks must be marked
// default-visibility or libplayos's weak reference stays NULL (no text entry).
#if defined(__GNUC__)
    #define PLAYOS_PLATFORM_HOOK __attribute__((visibility("default")))
#else
    #define PLAYOS_PLATFORM_HOOK
#endif

#define PLAYOS_TEXT_QCAP 16

static PlayOSTextEvent text_events[PLAYOS_TEXT_QCAP];
static unsigned text_events_head = 0;   // push index
static unsigned text_events_tail = 0;   // pop index

static void
text_events_reset(void)
{
    text_events_head = 0;
    text_events_tail = 0;
}

static void
text_events_push(PlayOSTextEventType type, const char *text)
{
    unsigned next = (text_events_head + 1u) % PLAYOS_TEXT_QCAP;
    if (next == text_events_tail)
        return;   // full: drop (the queue drains every frame)

    PlayOSTextEvent *ev = &text_events[text_events_head];
    memset(ev, 0, sizeof(*ev));
    ev->type = type;
    if (text != NULL)
        strncpy(ev->text, text, sizeof(ev->text) - 1);

    text_events_head = next;
}

static int
text_events_pop(PlayOSTextEvent *out)
{
    if (text_events_tail == text_events_head)
        return 0;

    *out = text_events[text_events_tail];
    text_events_tail = (text_events_tail + 1u) % PLAYOS_TEXT_QCAP;
    return 1;
}

static void
text_handle_changed(void *data, struct playos_text_v1 *proxy, const char *text)
{
    (void)data; (void)proxy;
    text_events_push(PLAYOS_TEXT_EVENT_CHANGED, text);
}

static void
text_handle_committed(void *data, struct playos_text_v1 *proxy, const char *text)
{
    (void)data; (void)proxy;
    text_events_push(PLAYOS_TEXT_EVENT_COMMITTED, text);
}

static void
text_handle_cancelled(void *data, struct playos_text_v1 *proxy)
{
    (void)data; (void)proxy;
    text_events_push(PLAYOS_TEXT_EVENT_CANCELLED, NULL);
}

// Every member must be set: libwayland aborts on a NULL listener slot.
static const struct playos_text_v1_listener text_listener = {
    .changed   = text_handle_changed,
    .committed = text_handle_committed,
    .cancelled = text_handle_cancelled,
};

// Registry listener: bind Wayland globals used by the shell.
static void
registry_handle_global(void *data, struct wl_registry *registry,
                       uint32_t name, const char *interface, uint32_t version)
{
    (void)data;

    if (strcmp(interface, wl_compositor_interface.name) == 0) {
        platform.compositor = wl_registry_bind(registry, name,
                                               &wl_compositor_interface, 4);
    } else if (strcmp(interface, xdg_wm_base_interface.name) == 0) {
        platform.xdg_wm_base = wl_registry_bind(registry, name,
                                                &xdg_wm_base_interface, 1);
    } else if (strcmp(interface, playos_manager_v1_interface.name) == 0) {
        platform.playos_manager = wl_registry_bind(registry, name,
                                                   &playos_manager_v1_interface, 1);
    } else if (strcmp(interface, playos_overlay_v1_interface.name) == 0) {
        platform.playos_overlay = wl_registry_bind(registry, name,
                                                   &playos_overlay_v1_interface, 2);
    } else if (strcmp(interface, playos_text_v1_interface.name) == 0) {
        platform.playos_text = wl_registry_bind(registry, name,
                                                &playos_text_v1_interface, 1);
        playos_text_v1_add_listener(platform.playos_text, &text_listener, NULL);
    }
}

static void
registry_handle_global_remove(void *data, struct wl_registry *registry,
                              uint32_t name)
{
    (void)data; (void)registry; (void)name;
}

static const struct wl_registry_listener registry_listener = {
    .global = registry_handle_global,
    .global_remove = registry_handle_global_remove,
};

// XDG surface configure: acknowledge; the real size arrives via the toplevel.
static void
xdg_surface_handle_configure(void *data, struct xdg_surface *xdg_surface,
                             uint32_t serial)
{
    (void)data;
    xdg_surface_ack_configure(xdg_surface, serial);
}

static const struct xdg_surface_listener xdg_surface_listener = {
    .configure = xdg_surface_handle_configure,
};

// XDG toplevel configure: record the compositor-assigned size and, if the
// EGL surface already exists, resize the native window and raylib viewport.
static void
xdg_toplevel_handle_configure(void *data, struct xdg_toplevel *toplevel,
                              int32_t w, int32_t h, struct wl_array *states)
{
    (void)data; (void)toplevel; (void)states;

    if (w > 0 && h > 0) {
        platform.pending_width = w;
        platform.pending_height = h;
        platform.configured = true;

        if (platform.egl_window) {
            wl_egl_window_resize(platform.egl_window, w, h, 0, 0);
            platform_set_render_size(w, h);
        }

        TRACELOG(LOG_INFO, "PLATFORM: PLAYOS: toplevel configured: %dx%d", w, h);
    }
}

static void
xdg_toplevel_handle_close(void *data, struct xdg_toplevel *toplevel)
{
    (void)data; (void)toplevel;
    TRACELOG(LOG_INFO, "PLATFORM: PLAYOS: close requested");
    CORE.Window.shouldClose = true;
}

static const struct xdg_toplevel_listener xdg_toplevel_listener = {
    .configure = xdg_toplevel_handle_configure,
    .close = xdg_toplevel_handle_close,
};

// Keep raylib's window/viewport state in sync with the real native size.
static void
platform_set_render_size(int width, int height)
{
    CORE.Window.display.width = width;
    CORE.Window.display.height = height;
    CORE.Window.screen.width = width;
    CORE.Window.screen.height = height;
    CORE.Window.render.width = width;
    CORE.Window.render.height = height;
    CORE.Window.currentFbo.width = width;
    CORE.Window.currentFbo.height = height;
    CORE.Window.renderOffset.x = 0;
    CORE.Window.renderOffset.y = 0;
    CORE.Window.screenScale = MatrixIdentity();

    rlViewport(0, 0, width, height);
    rlMatrixMode(RL_PROJECTION);
    rlLoadIdentity();
    rlOrtho(0, width, height, 0, 0.0f, 1.0f);
    rlMatrixMode(RL_MODELVIEW);
    rlLoadIdentity();
}

//----------------------------------------------------------------------------------
// Module Functions Definition: Window and Graphics Device
//----------------------------------------------------------------------------------

// Check if application should close
bool WindowShouldClose(void)
{
    if (CORE.Window.ready) return CORE.Window.shouldClose;
    else return true;
}

// Toggle fullscreen mode
void ToggleFullscreen(void)
{
    TRACELOG(LOG_WARNING, "ToggleFullscreen() not available on target platform");
}

// Toggle borderless windowed mode
void ToggleBorderlessWindowed(void)
{
    TRACELOG(LOG_WARNING, "ToggleBorderlessWindowed() not available on target platform");
}

// Set window state: maximized, if resizable
void MaximizeWindow(void)
{
    TRACELOG(LOG_WARNING, "MaximizeWindow() not available on target platform");
}

// Set window state: minimized
void MinimizeWindow(void)
{
    TRACELOG(LOG_WARNING, "MinimizeWindow() not available on target platform");
}

// Restore window from being minimized/maximized
void RestoreWindow(void)
{
    TRACELOG(LOG_WARNING, "RestoreWindow() not available on target platform");
}

// Set window configuration state using flags
void SetWindowState(unsigned int flags)
{
    TRACELOG(LOG_WARNING, "SetWindowState() not available on target platform");
}

// Clear window configuration state flags
void ClearWindowState(unsigned int flags)
{
    TRACELOG(LOG_WARNING, "ClearWindowState() not available on target platform");
}

// Set icon for window
void SetWindowIcon(Image image)
{
    TRACELOG(LOG_WARNING, "SetWindowIcon() not available on target platform");
}

// Set icon for window
void SetWindowIcons(Image *images, int count)
{
    TRACELOG(LOG_WARNING, "SetWindowIcons() not available on target platform");
}

// Set title for window
void SetWindowTitle(const char *title)
{
    CORE.Window.title = title;

    if (platform.xdg_toplevel) xdg_toplevel_set_title(platform.xdg_toplevel, title);
}

// Set window position on screen (windowed mode)
void SetWindowPosition(int x, int y)
{
    TRACELOG(LOG_WARNING, "SetWindowPosition() not available on target platform");
}

// Set monitor for the current window
void SetWindowMonitor(int monitor)
{
    TRACELOG(LOG_WARNING, "SetWindowMonitor() not available on target platform");
}

// Set window minimum dimensions (FLAG_WINDOW_RESIZABLE)
void SetWindowMinSize(int width, int height)
{
    CORE.Window.screenMin.width = width;
    CORE.Window.screenMin.height = height;
}

// Set window maximum dimensions (FLAG_WINDOW_RESIZABLE)
void SetWindowMaxSize(int width, int height)
{
    CORE.Window.screenMax.width = width;
    CORE.Window.screenMax.height = height;
}

// Set window dimensions
void SetWindowSize(int width, int height)
{
    TRACELOG(LOG_WARNING, "SetWindowSize() not available on target platform");
}

// Set window opacity, value opacity is between 0.0 and 1.0
void SetWindowOpacity(float opacity)
{
    TRACELOG(LOG_WARNING, "SetWindowOpacity() not available on target platform");
}

// Set window focused
void SetWindowFocused(void)
{
    TRACELOG(LOG_WARNING, "SetWindowFocused() not available on target platform");
}

// Get native window handle
void *GetWindowHandle(void)
{
    return (void *)platform.wl_display;
}

// Get number of monitors
int GetMonitorCount(void)
{
    return 1;
}

// Get current monitor where window is placed
int GetCurrentMonitor(void)
{
    return 0;
}

// Get selected monitor position
Vector2 GetMonitorPosition(int monitor)
{
    (void)monitor;
    return (Vector2){ 0, 0 };
}

// Get selected monitor width (currently used by monitor)
int GetMonitorWidth(int monitor)
{
    (void)monitor;
    return CORE.Window.display.width;
}

// Get selected monitor height (currently used by monitor)
int GetMonitorHeight(int monitor)
{
    (void)monitor;
    return CORE.Window.display.height;
}

// Get selected monitor physical width in millimetres
int GetMonitorPhysicalWidth(int monitor)
{
    (void)monitor;
    return 0;
}

// Get selected monitor physical height in millimetres
int GetMonitorPhysicalHeight(int monitor)
{
    (void)monitor;
    return 0;
}

// Get selected monitor refresh rate
int GetMonitorRefreshRate(int monitor)
{
    (void)monitor;
    return 0;
}

// Get the human-readable, UTF-8 encoded name of the selected monitor
const char *GetMonitorName(int monitor)
{
    (void)monitor;
    return "PlayOS Display";
}

// Get window position XY on monitor
Vector2 GetWindowPosition(void)
{
    return (Vector2){ 0, 0 };
}

// Get window scale DPI factor for current monitor
Vector2 GetWindowScaleDPI(void)
{
    return (Vector2){ 1.0f, 1.0f };
}

// Set clipboard text content
void SetClipboardText(const char *text)
{
    TRACELOG(LOG_WARNING, "SetClipboardText() not available on target platform");
}

// Get clipboard text content
// NOTE: returned string is allocated and freed by GLFW
const char *GetClipboardText(void)
{
    TRACELOG(LOG_WARNING, "GetClipboardText() not available on target platform");
    return NULL;
}

// Get clipboard image
Image GetClipboardImage(void)
{
    Image image = { 0 };

    TRACELOG(LOG_WARNING, "GetClipboardImage() not available on target platform");

    return image;
}

// Show mouse cursor
void ShowCursor(void)
{
    CORE.Input.Mouse.cursorHidden = false;
}

// Hides mouse cursor
void HideCursor(void)
{
    CORE.Input.Mouse.cursorHidden = true;
}

// Enables cursor (unlock cursor)
void EnableCursor(void)
{
    SetMousePosition(CORE.Window.screen.width/2, CORE.Window.screen.height/2);
    CORE.Input.Mouse.cursorHidden = false;
}

// Disables cursor (lock cursor)
void DisableCursor(void)
{
    SetMousePosition(CORE.Window.screen.width/2, CORE.Window.screen.height/2);
    CORE.Input.Mouse.cursorHidden = true;
}

static double
platform_now_s(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec + (double)ts.tv_nsec * 1e-9;
}

static void
platform_frame_cb_done(void *data, struct wl_callback *cb, uint32_t time_ms)
{
    (void)data;
    (void)time_ms;
    platform.frame_cb_done = true;
    if (platform.frame_cb == cb)
        platform.frame_cb = NULL;
    wl_callback_destroy(cb);
}

static const struct wl_callback_listener platform_frame_cb_listener = {
    .done = platform_frame_cb_done,
};

static void
platform_sleep_until(double deadline)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    double now = (double)ts.tv_sec + (double)ts.tv_nsec * 1e-9;
    double rem = deadline - now;
    if (rem <= 0.0005)
        return;

    long add_ns = (long)(rem * 1e9);
    ts.tv_nsec += add_ns;
    while (ts.tv_nsec >= 1000000000L)
    {
        ts.tv_nsec -= 1000000000L;
        ts.tv_sec += 1;
    }
    while (clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &ts, NULL) == EINTR)
        ;
}

// Wait for the compositor's frame callback, but never past the pacing
// deadline. A hidden or stalled surface may never deliver the callback; the
// timeout fallback still lands the frame on schedule instead of deadlocking.
static void
platform_wait_for_frame_cb(double deadline)
{
    if (platform.wl_display == NULL || platform.frame_cb == NULL)
        return;

    while (!platform.frame_cb_done && platform.frame_cb != NULL)
    {
        double now = platform_now_s();
        double rem = deadline - now;
        if (rem <= 0.0005)
            break;

        int timeout_ms = (int)(rem * 1000.0);
        if (timeout_ms < 1)
            timeout_ms = 1;

        if (wl_display_flush(platform.wl_display) < 0)
            break;

        while (wl_display_prepare_read(platform.wl_display) != 0)
        {
            if (wl_display_dispatch_pending(platform.wl_display) < 0)
                return;
        }

        struct pollfd pfd;
        pfd.fd = wl_display_get_fd(platform.wl_display);
        pfd.events = POLLIN;
        pfd.revents = 0;

        int pr = poll(&pfd, 1, timeout_ms);
        if (pr > 0)
        {
            if (wl_display_read_events(platform.wl_display) < 0)
                return;
            wl_display_dispatch_pending(platform.wl_display);
        }
        else
        {
            wl_display_cancel_read(platform.wl_display);
            break;
        }
    }
}

// Opt-in frame pacing for the shell (default off so the overlay and
// installer, which drive their own cadence, are unchanged).
RLAPI void platform_playos_set_frame_pacing(int enabled, double target_fps)
{
    platform.pacing_enabled = (enabled != 0) && (target_fps > 0.0);
    platform.pacing_interval = platform.pacing_enabled ? (1.0 / target_fps) : 0.0;
    platform.pacing_deadline = 0.0;
}

// Swap back buffer with front buffer (screen drawing)
void SwapScreenBuffer(void)
{
    if (!platform.pacing_enabled || platform.wl_surface == NULL ||
        platform.wl_display == NULL)
    {
        // Unpaced path (overlay/installer): eglSwapInterval(0) keeps
        // eglSwapBuffers non-blocking; PollInputEvents pumps Wayland events.
        eglSwapBuffers(platform.egl_display, platform.egl_surface);
        return;
    }

    double now = platform_now_s();
    if (platform.pacing_deadline <= 0.0 ||
        now - platform.pacing_deadline > 0.25 ||
        platform.pacing_deadline - now > platform.pacing_interval + 0.05)
        platform.pacing_deadline = now + platform.pacing_interval;

    // Request the next-frame callback BEFORE the swap commits the surface, so
    // it fires at the first compositor frame after this buffer.
    if (platform.frame_cb != NULL)
    {
        wl_callback_destroy(platform.frame_cb);
        platform.frame_cb = NULL;
    }
    platform.frame_cb_done = false;
    platform.frame_cb = wl_surface_frame(platform.wl_surface);
    if (platform.frame_cb != NULL)
        wl_callback_add_listener(platform.frame_cb, &platform_frame_cb_listener, NULL);

    eglSwapBuffers(platform.egl_display, platform.egl_surface);

    // Align to the compositor's next frame, then land on the absolute 60 Hz
    // deadline (on a 120 Hz panel that is every second vblank).
    platform_wait_for_frame_cb(platform.pacing_deadline);
    platform_sleep_until(platform.pacing_deadline);

    now = platform_now_s();
    platform.pacing_deadline += platform.pacing_interval;
    if (platform.pacing_deadline < now)
        platform.pacing_deadline = now + platform.pacing_interval;
}

//----------------------------------------------------------------------------------
// Module Functions Definition: Misc
//----------------------------------------------------------------------------------

// Get elapsed time measure in seconds since InitTimer()
double GetTime(void)
{
    double time = 0.0;
    struct timespec ts = { 0 };
    clock_gettime(CLOCK_MONOTONIC, &ts);
    unsigned long long int nanoSeconds = (unsigned long long int)ts.tv_sec*1000000000LLU + (unsigned long long int)ts.tv_nsec;
    time = (double)(nanoSeconds - CORE.Time.base)*1e-9;  // Elapsed time since InitTimer()

    return time;
}

// Open URL with default system browser (if available)
// NOTE: This function is only safe to use if you control the URL given.
// A user could craft a malicious string performing another action.
// Only call this function yourself not with user input or make sure to check the string yourself.
// Ref: https://github.com/raysan5/raylib/issues/686
void OpenURL(const char *url)
{
    // Security check to (partially) avoid malicious code on target platform
    if (strchr(url, '\'') != NULL) TRACELOG(LOG_WARNING, "SYSTEM: Provided URL could be potentially malicious, avoid [\'] character");
    else
    {
        // TODO: Load url using default browser
    }
}

//----------------------------------------------------------------------------------
// Module Functions Definition: Inputs
//----------------------------------------------------------------------------------

// Set internal gamepad mappings
int SetGamepadMappings(const char *mappings)
{
    TRACELOG(LOG_WARNING, "SetGamepadMappings() not implemented on target platform");
    return 0;
}

// Set gamepad vibration
void SetGamepadVibration(int gamepad, float leftMotor, float rightMotor, float duration)
{
    TRACELOG(LOG_WARNING, "SetGamepadVibration() not implemented on target platform");
}

// Set mouse position XY
void SetMousePosition(int x, int y)
{
    CORE.Input.Mouse.currentPosition = (Vector2){ (float)x, (float)y };
    CORE.Input.Mouse.previousPosition = CORE.Input.Mouse.currentPosition;
}

// Set mouse cursor
void SetMouseCursor(int cursor)
{
    TRACELOG(LOG_WARNING, "SetMouseCursor() not implemented on target platform");
}

// Get physical key name.
const char *GetKeyName(int key)
{
    TRACELOG(LOG_WARNING, "GetKeyName() not implemented on target platform");
    return "";
}

// Translate the PlayOS controller snapshot into raylib's gamepad subsystem.
//
// The PlayOS platform input API is the single source of truth for controller
// state: it owns evdev discovery/decoding and already strips the reserved
// SYSTEM/QUICK_MENU buttons, so this backend never exposes them to games.
static void PlayOSPollGamepad(void)
{
    const int gamepad = 0;   // PlayOS exposes a single logical controller
    PlayOSControllerState state;

    // Register previous gamepad button states before overwriting current ones.
    for (int k = 0; k < MAX_GAMEPAD_BUTTONS; k++)
    {
        CORE.Input.Gamepad.previousButtonState[gamepad][k] = CORE.Input.Gamepad.currentButtonState[gamepad][k];
    }

    if (playos_input_get_controller_state(&state) != 0)
    {
        // No controller connected: clear current buttons and mark not ready.
        memset(CORE.Input.Gamepad.currentButtonState[gamepad], 0, sizeof(CORE.Input.Gamepad.currentButtonState[gamepad]));
        CORE.Input.Gamepad.ready[gamepad] = false;
        CORE.Input.Gamepad.axisCount[gamepad] = 0;
        return;
    }

    CORE.Input.Gamepad.ready[gamepad] = true;
    strncpy(CORE.Input.Gamepad.name[gamepad], "PlayOS Controller", MAX_GAMEPAD_NAME_LENGTH - 1);
    CORE.Input.Gamepad.name[gamepad][MAX_GAMEPAD_NAME_LENGTH - 1] = '\0';

    // ── Buttons: PlayOS bitmask → raylib button indices ──────────────
    memset(CORE.Input.Gamepad.currentButtonState[gamepad], 0, sizeof(CORE.Input.Gamepad.currentButtonState[gamepad]));

    static const struct { playos_button_mask_t mask; int button; } buttonMap[] = {
        { PLAYOS_BUTTON_SOUTH,      GAMEPAD_BUTTON_RIGHT_FACE_DOWN  },  // A
        { PLAYOS_BUTTON_EAST,       GAMEPAD_BUTTON_RIGHT_FACE_RIGHT },  // B
        { PLAYOS_BUTTON_WEST,       GAMEPAD_BUTTON_RIGHT_FACE_LEFT  },  // X
        { PLAYOS_BUTTON_NORTH,      GAMEPAD_BUTTON_RIGHT_FACE_UP    },  // Y
        { PLAYOS_BUTTON_START,      GAMEPAD_BUTTON_MIDDLE_RIGHT     },
        { PLAYOS_BUTTON_SELECT,     GAMEPAD_BUTTON_MIDDLE_LEFT      },
        { PLAYOS_BUTTON_DPAD_UP,    GAMEPAD_BUTTON_LEFT_FACE_UP     },
        { PLAYOS_BUTTON_DPAD_DOWN,  GAMEPAD_BUTTON_LEFT_FACE_DOWN   },
        { PLAYOS_BUTTON_DPAD_LEFT,  GAMEPAD_BUTTON_LEFT_FACE_LEFT   },
        { PLAYOS_BUTTON_DPAD_RIGHT, GAMEPAD_BUTTON_LEFT_FACE_RIGHT  },
        { PLAYOS_BUTTON_L1,         GAMEPAD_BUTTON_LEFT_TRIGGER_1   },
        { PLAYOS_BUTTON_R1,         GAMEPAD_BUTTON_RIGHT_TRIGGER_1  },
        { PLAYOS_BUTTON_L3,         GAMEPAD_BUTTON_LEFT_THUMB       },
        { PLAYOS_BUTTON_R3,         GAMEPAD_BUTTON_RIGHT_THUMB      },
        // PLAYOS_BUTTON_SYSTEM (Guide), PLAYOS_BUTTON_QUICK_MENU and
        // PLAYOS_BUTTON_POWER are reserved — intentionally omitted from the
        // gamepad mapping.
    };

    for (size_t i = 0; i < sizeof(buttonMap)/sizeof(buttonMap[0]); i++)
    {
        if (state.buttons & buttonMap[i].mask)
            CORE.Input.Gamepad.currentButtonState[gamepad][buttonMap[i].button] = 1;
    }

    // ── Axes: sticks map 1:1, triggers [0,1] → [-1,1] ───────────────
    CORE.Input.Gamepad.axisState[gamepad][GAMEPAD_AXIS_LEFT_X]  = state.axes[PLAYOS_AXIS_LEFT_X];
    CORE.Input.Gamepad.axisState[gamepad][GAMEPAD_AXIS_LEFT_Y]  = state.axes[PLAYOS_AXIS_LEFT_Y];
    CORE.Input.Gamepad.axisState[gamepad][GAMEPAD_AXIS_RIGHT_X] = state.axes[PLAYOS_AXIS_RIGHT_X];
    CORE.Input.Gamepad.axisState[gamepad][GAMEPAD_AXIS_RIGHT_Y] = state.axes[PLAYOS_AXIS_RIGHT_Y];

    // Raylib triggers rest at -1 and reach +1 when fully pressed (GLFW
    // convention); PlayOS reports trigger pressure in [0,1].
    CORE.Input.Gamepad.axisState[gamepad][GAMEPAD_AXIS_LEFT_TRIGGER]  = state.axes[PLAYOS_AXIS_LEFT_TRIGGER]*2.0f - 1.0f;
    CORE.Input.Gamepad.axisState[gamepad][GAMEPAD_AXIS_RIGHT_TRIGGER] = state.axes[PLAYOS_AXIS_RIGHT_TRIGGER]*2.0f - 1.0f;

    // Synthesize second-trigger buttons (L2/R2) from trigger pressure so they
    // are queryable as buttons too, matching the desktop (GLFW) backend.
    if (CORE.Input.Gamepad.axisState[gamepad][GAMEPAD_AXIS_LEFT_TRIGGER] > 0.1f)
        CORE.Input.Gamepad.currentButtonState[gamepad][GAMEPAD_BUTTON_LEFT_TRIGGER_2] = 1;
    if (CORE.Input.Gamepad.axisState[gamepad][GAMEPAD_AXIS_RIGHT_TRIGGER] > 0.1f)
        CORE.Input.Gamepad.currentButtonState[gamepad][GAMEPAD_BUTTON_RIGHT_TRIGGER_2] = 1;

    CORE.Input.Gamepad.axisCount[gamepad] = GAMEPAD_AXIS_RIGHT_TRIGGER + 1; // 6 axes

    // Track the most recently pressed button for GetGamepadButtonPressed()
    // (used by input-remapping UIs). Set on press; persists across frames.
    for (int b = 0; b < MAX_GAMEPAD_BUTTONS; b++)
    {
        if (CORE.Input.Gamepad.currentButtonState[gamepad][b] &&
            !CORE.Input.Gamepad.previousButtonState[gamepad][b])
        {
            CORE.Input.Gamepad.lastButtonPressed = b;
        }
    }
}

// Register all input events
// NOTE: PlayOS keyboard/mouse input is owned by src/input.c (direct evdev);
//       gamepad input is translated from the platform input API above.
//----------------------------------------------------------------------------------
// Touch: mirrors the controller path above. libplayos reads the panel from evdev
// in this process, so there is no compositor or Wayland involvement (ADR-0013).
// Points arrive normalised 0..1 and are scaled into raylib's screen space.
//----------------------------------------------------------------------------------
static void PlayOSPollTouch(void)
{
    static int supported = -1;
    PlayOSTouchPoint points[PLAYOS_TOUCH_POINT_MAX];
    int count;

    if (supported < 0) supported = playos_input_touch_supported();

    if (supported != 1)
    {
        CORE.Input.Touch.pointCount = 0;
        return;
    }

    count = playos_input_get_touch_state(points, PLAYOS_TOUCH_POINT_MAX);
    if (count < 0) count = 0;
    if (count > MAX_TOUCH_POINTS) count = MAX_TOUCH_POINTS;

    for (int i = 0; i < count; i++)
    {
        CORE.Input.Touch.position[i].x = points[i].x*(float)GetScreenWidth();
        CORE.Input.Touch.position[i].y = points[i].y*(float)GetScreenHeight();
        CORE.Input.Touch.pointId[i] = points[i].id;
        CORE.Input.Touch.currentTouchState[i] = 1;
    }

    // Points beyond the current count must be cleared, or a finger that lifted
    // stays "down" forever and IsGestureDetected() never fires again.
    for (int i = count; i < MAX_TOUCH_POINTS; i++)
    {
        CORE.Input.Touch.currentTouchState[i] = 0;
        CORE.Input.Touch.pointId[i] = 0;
    }

    CORE.Input.Touch.pointCount = count;
}

void PollInputEvents(void)
{
#if SUPPORT_GESTURES_SYSTEM
    // NOTE: Gestures update must be called every frame to reset gestures correctly
    // because ProcessGestureEvent() is called on an event, not every frame
    UpdateGestures();
#endif

    // Reset keys/chars pressed registered
    CORE.Input.Keyboard.keyPressedQueueCount = 0;
    CORE.Input.Keyboard.charPressedQueueCount = 0;

    // Reset key repeats
    for (int i = 0; i < MAX_KEYBOARD_KEYS; i++) CORE.Input.Keyboard.keyRepeatInFrame[i] = 0;

    // Refresh raylib's gamepad state from the PlayOS controller snapshot.
    PlayOSPollGamepad();

    // Refresh raylib's touch state from the PlayOS panel snapshot.
    PlayOSPollTouch();

    // Register previous touch states
    for (int i = 0; i < MAX_TOUCH_POINTS; i++) CORE.Input.Touch.previousTouchState[i] = CORE.Input.Touch.currentTouchState[i];

    // Register previous keys states
    for (int i = 0; i < 260; i++)
    {
        CORE.Input.Keyboard.previousKeyState[i] = CORE.Input.Keyboard.currentKeyState[i];
        CORE.Input.Keyboard.keyRepeatInFrame[i] = 0;
    }

    // Pump Wayland events non-blockingly so xdg configure, wl_callback and
    // playos_manager events are processed every frame without stalling.
    if (platform.wl_display)
    {
        wl_display_dispatch_pending(platform.wl_display);
        wl_display_flush(platform.wl_display);
    }
}

//----------------------------------------------------------------------------------
// PlayOS-specific accessor (used by main.c for trusted shell registration)
//----------------------------------------------------------------------------------

// Get the bound playos_manager_v1 proxy (may be NULL if the compositor does
// not advertise the PlayOS manager global).
RLAPI struct playos_manager_v1 *platform_get_playos_manager(void)
{
    return platform.playos_manager;
}

// Get the bound playos_overlay_v1 proxy (may be NULL if the compositor does
// not advertise the PlayOS overlay global).
RLAPI struct playos_overlay_v1 *platform_get_playos_overlay(void)
{
    return platform.playos_overlay;
}

// Get the bound wl_surface (NULL until InitPlatform creates it).
RLAPI struct wl_surface *platform_get_wl_surface(void)
{
    return platform.wl_surface;
}

// Flush queued Wayland requests immediately. Used by the overlay so
// control-plane requests (request_dismiss, terminate) reach the compositor
// without waiting for the next frame pump.
RLAPI void platform_playos_flush(void)
{
    if (platform.wl_display) wl_display_flush(platform.wl_display);
}

// Connect to the Wayland display and bind the required globals WITHOUT
// creating a surface. The overlay calls this before InitWindow() so it can
// register as an overlay before the xdg_toplevel is created — otherwise the
// shell/compositor ordering classifies the surface as a GAME window.
RLAPI int platform_playos_preconnect(void)
{
    if (platform.wl_display != NULL) return 0;
    return playos_wayland_connect();
}

//----------------------------------------------------------------------------------
// Text-entry transport hooks
//----------------------------------------------------------------------------------
// Strong definitions that satisfy libplayos's weak references. Marked with
// default visibility because raylib is built with C_VISIBILITY_PRESET hidden.

PLAYOS_PLATFORM_HOOK int playos__platform_text_supported(void)
{
    return platform.playos_text != NULL;
}

PLAYOS_PLATFORM_HOOK void playos__platform_text_cancel(void)
{
    if (platform.playos_text != NULL)
    {
        playos_text_v1_dismiss(platform.playos_text);
        if (platform.wl_display != NULL) wl_display_flush(platform.wl_display);
    }
    text_events_reset();
}

PLAYOS_PLATFORM_HOOK int playos__platform_text_request(const PlayOSTextRequest *req)
{
    if (platform.playos_text == NULL || req == NULL) return -1;

    // Start each request with an empty queue so a stale commit/cancel from a
    // previous request cannot be read as this one's.
    text_events_reset();

    playos_text_v1_request_text(platform.playos_text,
                                (req->prompt != NULL) ? req->prompt : "",
                                req->max_len,
                                (req->masked != 0) ? 1u : 0u);

    if (platform.wl_display != NULL) wl_display_flush(platform.wl_display);
    return 0;
}

PLAYOS_PLATFORM_HOOK int playos__platform_text_poll(PlayOSTextEvent *ev)
{
    if (ev == NULL) return 0;
    return text_events_pop(ev);
}

//----------------------------------------------------------------------------------
// Module Internal Functions Definition
//----------------------------------------------------------------------------------

// Connect to the Wayland display, discover globals and bind the compositor,
// xdg_wm_base and PlayOS manager/overlay interfaces. Surface creation is left
// to InitPlatform.
static int playos_wayland_connect(void)
{
    // Determine the Wayland display name
    const char *display_name = getenv("WAYLAND_DISPLAY");
    if ((display_name == NULL) || (display_name[0] == '\0')) display_name = "playos-0";

    platform.wl_display = wl_display_connect(display_name);
    if (platform.wl_display == NULL)
    {
        TRACELOG(LOG_FATAL, "PLATFORM: PLAYOS: Failed to connect to Wayland display %s", display_name);
        return -1;
    }

    platform.registry = wl_display_get_registry(platform.wl_display);
    wl_registry_add_listener(platform.registry, &registry_listener, NULL);
    wl_display_roundtrip(platform.wl_display);

    if ((platform.compositor == NULL) || (platform.xdg_wm_base == NULL))
    {
        TRACELOG(LOG_FATAL, "PLATFORM: PLAYOS: Required Wayland globals missing");
        return -1;
    }

    return 0;
}

// Initialize platform: graphics, inputs and more
int InitPlatform(void)
{
    FLAG_SET(CORE.Window.flags, FLAG_FULLSCREEN_MODE);

    if (platform.wl_display == NULL)
    {
        if (playos_wayland_connect() != 0) return -1;
    }

    // Create the fullscreen xdg_toplevel surface
    platform.wl_surface = wl_compositor_create_surface(platform.compositor);
    platform.xdg_surface = xdg_wm_base_get_xdg_surface(platform.xdg_wm_base, platform.wl_surface);
    xdg_surface_add_listener(platform.xdg_surface, &xdg_surface_listener, NULL);
    platform.xdg_toplevel = xdg_surface_get_toplevel(platform.xdg_surface);
    xdg_toplevel_add_listener(platform.xdg_toplevel, &xdg_toplevel_listener, NULL);
    xdg_toplevel_set_title(platform.xdg_toplevel,
                           (CORE.Window.title != NULL)? CORE.Window.title : "PlayOS Shell");
    xdg_toplevel_set_fullscreen(platform.xdg_toplevel, NULL);
    wl_surface_commit(platform.wl_surface);
    wl_display_roundtrip(platform.wl_display);

    // Use the compositor-assigned size (fullscreen) when available; fall back
    // to the InitWindow() requested size otherwise.
    int width = CORE.Window.screen.width;
    int height = CORE.Window.screen.height;
    if (platform.configured && (platform.pending_width > 0) && (platform.pending_height > 0))
    {
        width = platform.pending_width;
        height = platform.pending_height;
    }

    // Initialize EGL display and context (mirrors the shell's prior EGL path)
    platform.egl_display = eglGetDisplay((EGLNativeDisplayType)platform.wl_display);
    if (platform.egl_display == EGL_NO_DISPLAY)
    {
        TRACELOG(LOG_FATAL, "PLATFORM: PLAYOS: eglGetDisplay failed");
        return -1;
    }

    EGLint major, minor;
    if (!eglInitialize(platform.egl_display, &major, &minor))
    {
        TRACELOG(LOG_FATAL, "PLATFORM: PLAYOS: eglInitialize failed: 0x%x", eglGetError());
        return -1;
    }

    TRACELOG(LOG_INFO, "PLATFORM: PLAYOS: EGL %d.%d initialized", major, minor);

#if defined(GRAPHICS_API_OPENGL_43)
    if (!eglBindAPI(EGL_OPENGL_API))
    {
        TRACELOG(LOG_FATAL, "PLATFORM: PLAYOS: eglBindAPI(OpenGL) failed: 0x%x", eglGetError());
        return -1;
    }

    EGLint config_attrs[] = {
        EGL_SURFACE_TYPE,    EGL_WINDOW_BIT,
        EGL_RED_SIZE,        8,
        EGL_GREEN_SIZE,      8,
        EGL_BLUE_SIZE,       8,
        EGL_ALPHA_SIZE,      8,
        EGL_RENDERABLE_TYPE, EGL_OPENGL_BIT,
        EGL_SAMPLE_BUFFERS,  1,
        EGL_SAMPLES,         4,
        EGL_NONE
    };
    EGLint num_configs;
    if (!eglChooseConfig(platform.egl_display, config_attrs, &platform.egl_config, 1, &num_configs) ||
        (num_configs == 0))
    {
        EGLint fallback_attrs[] = {
            EGL_SURFACE_TYPE,    EGL_WINDOW_BIT,
            EGL_RED_SIZE,        8,
            EGL_GREEN_SIZE,      8,
            EGL_BLUE_SIZE,       8,
            EGL_ALPHA_SIZE,      8,
            EGL_RENDERABLE_TYPE, EGL_OPENGL_BIT,
            EGL_NONE
        };
        TRACELOG(LOG_WARNING, "PLATFORM: PLAYOS: 4x MSAA EGL config unavailable; using single-sample");
        if (!eglChooseConfig(platform.egl_display, fallback_attrs, &platform.egl_config, 1, &num_configs) ||
            (num_configs == 0))
        {
            TRACELOG(LOG_FATAL, "PLATFORM: PLAYOS: no suitable EGL config");
            return -1;
        }
    }
    {
        EGLint samples = 0;
        if (eglGetConfigAttrib(platform.egl_display, platform.egl_config, EGL_SAMPLES, &samples))
            TRACELOG(LOG_INFO, "PLATFORM: PLAYOS: EGL config samples=%d", samples);
    }

    EGLint ctx_attrs[] = {
        EGL_CONTEXT_MAJOR_VERSION, 4,
        EGL_CONTEXT_MINOR_VERSION, 3,
        EGL_CONTEXT_OPENGL_PROFILE_MASK, EGL_CONTEXT_OPENGL_CORE_PROFILE_BIT,
        EGL_NONE
    };
#else
    if (!eglBindAPI(EGL_OPENGL_ES_API))
    {
        TRACELOG(LOG_FATAL, "PLATFORM: PLAYOS: eglBindAPI(ES) failed: 0x%x", eglGetError());
        return -1;
    }

    EGLint config_attrs[] = {
        EGL_SURFACE_TYPE,    EGL_WINDOW_BIT,
        EGL_RED_SIZE,        8,
        EGL_GREEN_SIZE,      8,
        EGL_BLUE_SIZE,       8,
        EGL_ALPHA_SIZE,      8,
        EGL_RENDERABLE_TYPE, (rlGetVersion() == RL_OPENGL_ES_30) ? EGL_OPENGL_ES3_BIT : EGL_OPENGL_ES2_BIT,
        EGL_SAMPLE_BUFFERS,  1,
        EGL_SAMPLES,         4,
        EGL_NONE
    };
    EGLint num_configs;
    if (!eglChooseConfig(platform.egl_display, config_attrs, &platform.egl_config, 1, &num_configs) ||
        (num_configs == 0))
    {
        EGLint fallback_attrs[] = {
            EGL_SURFACE_TYPE,    EGL_WINDOW_BIT,
            EGL_RED_SIZE,        8,
            EGL_GREEN_SIZE,      8,
            EGL_BLUE_SIZE,       8,
            EGL_ALPHA_SIZE,      8,
            EGL_RENDERABLE_TYPE, (rlGetVersion() == RL_OPENGL_ES_30) ? EGL_OPENGL_ES3_BIT : EGL_OPENGL_ES2_BIT,
            EGL_NONE
        };
        TRACELOG(LOG_WARNING, "PLATFORM: PLAYOS: 4x MSAA EGL config unavailable; using single-sample");
        if (!eglChooseConfig(platform.egl_display, fallback_attrs, &platform.egl_config, 1, &num_configs) ||
            (num_configs == 0))
        {
            TRACELOG(LOG_FATAL, "PLATFORM: PLAYOS: no suitable EGL config");
            return -1;
        }
    }
    {
        EGLint samples = 0;
        if (eglGetConfigAttrib(platform.egl_display, platform.egl_config, EGL_SAMPLES, &samples))
            TRACELOG(LOG_INFO, "PLATFORM: PLAYOS: EGL config samples=%d", samples);
    }

    EGLint ctx_attrs[] = {
        EGL_CONTEXT_CLIENT_VERSION, (rlGetVersion() == RL_OPENGL_ES_30) ? 3 : 2,
        EGL_NONE
    };
#endif
    platform.egl_context = eglCreateContext(platform.egl_display, platform.egl_config,
                                            EGL_NO_CONTEXT, ctx_attrs);
    if (platform.egl_context == EGL_NO_CONTEXT)
    {
        TRACELOG(LOG_FATAL, "PLATFORM: PLAYOS: eglCreateContext failed: 0x%x", eglGetError());
        return -1;
    }

    // Never throttle inside eglSwapBuffers — the compositor presents at its
    // own vsync and the shell renders unthrottled (matching the test-client).
    eglSwapInterval(platform.egl_display, 0);

    // Create the native window + EGL surface
    platform.egl_window = wl_egl_window_create(platform.wl_surface, width, height);
    if (platform.egl_window == NULL)
    {
        TRACELOG(LOG_FATAL, "PLATFORM: PLAYOS: wl_egl_window_create failed");
        return -1;
    }

    platform.egl_surface = eglCreateWindowSurface(platform.egl_display, platform.egl_config,
                                                  (EGLNativeWindowType)platform.egl_window, NULL);
    if (platform.egl_surface == EGL_NO_SURFACE)
    {
        TRACELOG(LOG_FATAL, "PLATFORM: PLAYOS: eglCreateWindowSurface failed: 0x%x", eglGetError());
        return -1;
    }

    if (!eglMakeCurrent(platform.egl_display, platform.egl_surface, platform.egl_surface,
                        platform.egl_context))
    {
        TRACELOG(LOG_FATAL, "PLATFORM: PLAYOS: eglMakeCurrent failed: 0x%x", eglGetError());
        return -1;
    }

    // Load OpenGL entry points before any rl* or GL call: platform_set_render_size()
    // calls rlViewport/rlOrtho, which go through GLAD in the desktop GL43 build.
    rlLoadExtensions(eglGetProcAddress);

    // Sync raylib window/render/viewport state to the real native size
    platform_set_render_size(width, height);
    CORE.Window.ready = true;

    // Log GPU info
    const GLubyte *gpu_renderer = glGetString(GL_RENDERER);
    const GLubyte *gpu_vendor   = glGetString(GL_VENDOR);
    const GLubyte *gpu_version  = glGetString(GL_VERSION);
#if defined(GRAPHICS_API_OPENGL_43)
    TRACELOG(LOG_INFO, "PLATFORM: PLAYOS: GPU: %s / %s / OpenGL %s",
             gpu_vendor   ? (const char *)gpu_vendor   : "?",
             gpu_renderer ? (const char *)gpu_renderer : "?",
             gpu_version  ? (const char *)gpu_version  : "?");
#else
    TRACELOG(LOG_INFO, "PLATFORM: PLAYOS: GPU: %s / %s / GLES %s",
             gpu_vendor   ? (const char *)gpu_vendor   : "?",
             gpu_renderer ? (const char *)gpu_renderer : "?",
             gpu_version  ? (const char *)gpu_version  : "?");
#endif

    TRACELOG(LOG_INFO, "DISPLAY: Device initialized successfully");
    TRACELOG(LOG_INFO, "    > Display size: %i x %i", CORE.Window.display.width, CORE.Window.display.height);
    TRACELOG(LOG_INFO, "    > Screen size:  %i x %i", CORE.Window.screen.width, CORE.Window.screen.height);
    TRACELOG(LOG_INFO, "    > Render size:  %i x %i", CORE.Window.render.width, CORE.Window.render.height);

    // Initialize timing system
    InitTimer();

    // Initialize storage system
    CORE.Storage.basePath = GetWorkingDirectory();

    TRACELOG(LOG_INFO, "PLATFORM: PLAYOS: Initialized successfully");

    return 0;
}

// Close platform
void ClosePlatform(void)
{
    if (platform.egl_display != EGL_NO_DISPLAY)
    {
        eglMakeCurrent(platform.egl_display, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
        if (platform.egl_surface != EGL_NO_SURFACE)
            eglDestroySurface(platform.egl_display, platform.egl_surface);
        if (platform.egl_context != EGL_NO_CONTEXT)
            eglDestroyContext(platform.egl_display, platform.egl_context);
        eglTerminate(platform.egl_display);
    }

    if (platform.egl_window)    wl_egl_window_destroy(platform.egl_window);
    if (platform.playos_text)     playos_text_v1_destroy(platform.playos_text);
    if (platform.playos_overlay)  playos_overlay_v1_destroy(platform.playos_overlay);
    if (platform.playos_manager) playos_manager_v1_destroy(platform.playos_manager);
    if (platform.xdg_toplevel)  xdg_toplevel_destroy(platform.xdg_toplevel);
    if (platform.xdg_surface)   xdg_surface_destroy(platform.xdg_surface);
    if (platform.wl_surface)    wl_surface_destroy(platform.wl_surface);
    if (platform.xdg_wm_base)   xdg_wm_base_destroy(platform.xdg_wm_base);
    if (platform.compositor)    wl_compositor_destroy(platform.compositor);
    if (platform.registry)      wl_registry_destroy(platform.registry);
    if (platform.wl_display)    wl_display_disconnect(platform.wl_display);
}

// EOF
