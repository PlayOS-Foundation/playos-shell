/**
 * render_util.c — thin rendering wrappers over the Raylib 6.0 draw API
 *
 * The shell no longer owns GLES2 state: all drawing is delegated to Raylib
 * through these one-line helpers so the screen_* modules keep their existing
 * render_* call sites. Text uses Raylib's built-in default font (the retired
 * 5×7 bitmap font and raw GLSL shaders are gone).
 *
 * SPDX-License-Identifier: MIT
 */

#include "shell.h"
#include "ui_metrics.h"
#include "render_math.h"
#include "shell_fonts.h"
#include "shell_strings.h"
#include "shell_font_codepoints.h"
#include "shell_tokens.h"
#include "raylib.h"
#include "rlgl.h"
#include "playos/playos_logging.h"

#include <math.h>
#include <stddef.h>
#include <string.h>
#include <stdio.h>

/* Single UI font shared by every text draw (Sprint 9). Loaded from a TTF at
 * startup; on any failure we keep texture.id == 0 and the helpers fall back
 * to Raylib's built-in default font, so text can never disappear. */
static Font s_ui_font = { 0 };
static Font s_ui_font_bold = { 0 };
static Font s_login_body = { 0 };
static Font s_login_body_medium = { 0 };
static Font s_login_display = { 0 };
static Font s_login_display_semibold = { 0 };
static Font s_login_mono = { 0 };



/* Convert the shell's normalized RGBA (0.0–1.0) convention to a raylib Color */
static Color
color_from_rgba(float r, float g, float b, float a)
{
    return (Color){
        (unsigned char)(r * 255.0f),
        (unsigned char)(g * 255.0f),
        (unsigned char)(b * 255.0f),
        (unsigned char)(a * 255.0f)
    };
}

void
render_begin_frame(float r, float g, float b, float a)
{
    BeginDrawing();
    ClearBackground(color_from_rgba(r, g, b, a));
}

void
render_end_frame(struct playos_shell *s)
{
    (void)s;
    EndDrawing();
}

void
render_draw_rect(float x, float y, float w, float h,
                 float r, float g, float b, float a)
{
    DrawRectangleRec((Rectangle){ x, y, w, h }, color_from_rgba(r, g, b, a));
}

void
render_draw_rect_gradient_v(float x, float y, float w, float h,
                            float r0, float g0, float b0, float a0,
                            float r1, float g1, float b1, float a1)
{
    DrawRectangleGradientV((int)x, (int)y, (int)w, (int)h,
                           color_from_rgba(r0, g0, b0, a0),
                           color_from_rgba(r1, g1, b1, a1));
}

void
render_draw_triangle(float x1, float y1, float x2, float y2,
                     float x3, float y3,
                     float r, float g, float b, float a)
{
    DrawTriangle((Vector2){ x1, y1 },
                 (Vector2){ x2, y2 },
                 (Vector2){ x3, y3 },
                 color_from_rgba(r, g, b, a));
}

/* ── SDF-shaded primitives (Sprint 75) ─────────────────────────────────
 * The fragment shader mirrors src/sdf_math.c. Quad coordinates are shell
 * pixels (top-left origin); gl_FragCoord is converted with the viewport
 * height. Every draw uses one flushed quad because SetShaderValue() does
 * not flush Raylib's rlgl batch. */
static Shader s_sdf_shader = { 0 };
static bool   s_sdf_tried = false;
static bool   s_sdf_ready = false;
static int    s_sdf_loc_viewport_h = -1;
static int    s_sdf_loc_center = -1;
static int    s_sdf_loc_half = -1;
static int    s_sdf_loc_radius = -1;
static int    s_sdf_loc_inner = -1;
static int    s_sdf_loc_outer = -1;
static int    s_sdf_loc_thick = -1;
static int    s_sdf_loc_arc_mid = -1;
static int    s_sdf_loc_arc_half = -1;
static int    s_sdf_loc_mode = -1;

static const char *s_sdf_vs =
    "#version 100\n"
    "attribute vec3 vertexPosition;\n"
    "attribute vec2 vertexTexCoord;\n"
    "attribute vec4 vertexColor;\n"
    "uniform mat4 mvp;\n"
    "varying vec4 fragColor;\n"
    "void main() {\n"
    "    fragColor = vertexColor;\n"
    "    gl_Position = mvp * vec4(vertexPosition, 1.0);\n"
    "}\n";

static const char *s_sdf_fs =
    "#version 100\n"
    "precision highp float;\n"
    "varying vec4 fragColor;\n"
    "uniform float uViewportH;\n"
    "uniform vec2 uCenter;\n"
    "uniform vec2 uHalf;\n"
    "uniform float uRadius;\n"
    "uniform float uInner;\n"
    "uniform float uOuter;\n"
    "uniform float uThick;\n"
    "uniform float uArcMid;\n"
    "uniform float uArcHalf;\n"
    "uniform float uMode;\n"
    "float sd_round_box(vec2 p, vec2 b, float r) {\n"
    "    vec2 q = abs(p) - b + vec2(r);\n"
    "    return length(max(q, 0.0)) + min(max(q.x, q.y), 0.0) - r;\n"
    "}\n"
    "float coverage(float d) {\n"
    "    return clamp(0.5 - d, 0.0, 1.0);\n"
    "}\n"
    "void main() {\n"
    "    vec2 p = vec2(gl_FragCoord.x, uViewportH - gl_FragCoord.y) - uCenter;\n"
    "    float d;\n"
    "    if (uMode < 0.5) {\n"
    "        d = sd_round_box(p, uHalf, uRadius);\n"
    "    } else if (uMode < 1.5) {\n"
    "        float di = sd_round_box(p, uHalf, uRadius);\n"
    "        float dout = sd_round_box(p, uHalf + vec2(uThick), uRadius + uThick);\n"
    "        d = max(dout, -di);\n"
    "    } else {\n"
    "        float len = length(p);\n"
    "        if (uInner <= 0.0) d = len - uOuter;\n"
    "        else d = max(len - uOuter, uInner - len);\n"
    "        if (uArcHalf < 180.0 && len > 0.0) {\n"
    "            float ang = atan(p.y, p.x) * 57.29577951308232;\n"
    "            float delta = mod(ang - uArcMid + 180.0, 360.0) - 180.0;\n"
    "            float angular = (abs(delta) - uArcHalf) * 0.017453292519943295 * len;\n"
    "            d = max(d, angular);\n"
    "        }\n"
    "    }\n"
    "    gl_FragColor = vec4(fragColor.rgb, fragColor.a * coverage(d));\n"
    "}\n";

static void
sdf_shader_init(void)
{
    if (s_sdf_tried)
        return;
    s_sdf_tried = true;

    s_sdf_shader = LoadShaderFromMemory(s_sdf_vs, s_sdf_fs);
    if (!(s_sdf_shader.id > 0 &&
          s_sdf_shader.id != rlGetShaderIdDefault())) {
        /* No owned shader here: never unload the raylib default program. */
        PLAYOS_LOG_W("shell", "sdf shader unavailable — using raylib shape fallback");
        s_sdf_shader.id = 0;
        return;
    }

    s_sdf_loc_viewport_h = GetShaderLocation(s_sdf_shader, "uViewportH");
    s_sdf_loc_center     = GetShaderLocation(s_sdf_shader, "uCenter");
    s_sdf_loc_half       = GetShaderLocation(s_sdf_shader, "uHalf");
    s_sdf_loc_radius     = GetShaderLocation(s_sdf_shader, "uRadius");
    s_sdf_loc_inner      = GetShaderLocation(s_sdf_shader, "uInner");
    s_sdf_loc_outer      = GetShaderLocation(s_sdf_shader, "uOuter");
    s_sdf_loc_thick      = GetShaderLocation(s_sdf_shader, "uThick");
    s_sdf_loc_arc_mid    = GetShaderLocation(s_sdf_shader, "uArcMid");
    s_sdf_loc_arc_half   = GetShaderLocation(s_sdf_shader, "uArcHalf");
    s_sdf_loc_mode       = GetShaderLocation(s_sdf_shader, "uMode");

    if (s_sdf_loc_viewport_h < 0 || s_sdf_loc_center < 0 ||
        s_sdf_loc_half < 0 || s_sdf_loc_radius < 0 ||
        s_sdf_loc_inner < 0 || s_sdf_loc_outer < 0 ||
        s_sdf_loc_thick < 0 || s_sdf_loc_arc_mid < 0 ||
        s_sdf_loc_arc_half < 0 || s_sdf_loc_mode < 0) {
        PLAYOS_LOG_W("shell", "sdf shader missing uniforms — using raylib shape fallback");
        UnloadShader(s_sdf_shader);   /* owned shader; never the default one */
        s_sdf_shader.id = 0;
        return;
    }
    s_sdf_ready = true;
}

static bool
sdf_begin(void)
{
    sdf_shader_init();
    if (!s_sdf_ready)
        return false;
    BeginShaderMode(s_sdf_shader);
    return true;
}

static void
sdf_end(void)
{
    rlDrawRenderBatchActive();
    EndShaderMode();
}

static void
sdf_set_float(int loc, float v)
{
    SetShaderValue(s_sdf_shader, loc, &v, SHADER_UNIFORM_FLOAT);
}

static void
sdf_set_vec2(int loc, float x, float y)
{
    float v[2] = { x, y };
    SetShaderValue(s_sdf_shader, loc, v, SHADER_UNIFORM_VEC2);
}

static bool
sdf_draw_box(float x, float y, float w, float h, float radius, float thick,
             bool outline, float r, float g, float b, float a)
{
    float hx, hy, rr, pad, cx, cy;

    if (w <= 0.0f || h <= 0.0f)
        return true;
    if (outline && thick <= 0.0f)
        return true;
    if (radius < 0.0f)
        radius = 0.0f;
    hx = w * 0.5f;
    hy = h * 0.5f;
    rr = radius > (hx < hy ? hx : hy) ? (hx < hy ? hx : hy) : radius;

    if (!sdf_begin())
        return false;
    pad = (outline ? thick : 0.0f) + UI_SDF_AA_PAD_PX;
    cx = x + hx;
    cy = y + hy;
    sdf_set_float(s_sdf_loc_viewport_h, (float)GetScreenHeight());
    sdf_set_vec2(s_sdf_loc_center, cx, cy);
    sdf_set_vec2(s_sdf_loc_half, hx, hy);
    sdf_set_float(s_sdf_loc_radius, rr);
    sdf_set_float(s_sdf_loc_inner, 0.0f);
    sdf_set_float(s_sdf_loc_outer, 0.0f);
    sdf_set_float(s_sdf_loc_thick, outline ? thick : 0.0f);
    sdf_set_float(s_sdf_loc_arc_mid, 0.0f);
    sdf_set_float(s_sdf_loc_arc_half, 180.0f);
    sdf_set_float(s_sdf_loc_mode, outline ? 1.0f : 0.0f);
    DrawRectangleRec((Rectangle){ x - pad, y - pad, w + pad * 2.0f,
                                  h + pad * 2.0f },
                     color_from_rgba(r, g, b, a));
    sdf_end();
    return true;
}

static bool
sdf_draw_radial(float cx, float cy, float inner, float outer,
                float start_angle, float end_angle,
                float r, float g, float b, float a)
{
    float span, mid, half_span, bounds;

    if (start_angle == end_angle)
        return true;
    if (end_angle < start_angle) {
        float tmp = start_angle;
        start_angle = end_angle;
        end_angle = tmp;
    }
    if (outer < inner) {
        float tmp = outer;
        outer = inner;
        inner = tmp;
    }
    if (inner < 0.0f)
        inner = 0.0f;
    if (outer <= 0.0f)
        return true;

    span = end_angle - start_angle;
    if (span >= 360.0f) {
        mid = 0.0f;
        half_span = 180.0f;
    } else {
        mid = (start_angle + end_angle) * 0.5f;
        half_span = span * 0.5f;
    }

    if (!sdf_begin())
        return false;
    bounds = outer + UI_SDF_AA_PAD_PX;
    sdf_set_float(s_sdf_loc_viewport_h, (float)GetScreenHeight());
    sdf_set_vec2(s_sdf_loc_center, cx, cy);
    sdf_set_vec2(s_sdf_loc_half, 0.0f, 0.0f);
    sdf_set_float(s_sdf_loc_radius, 0.0f);
    sdf_set_float(s_sdf_loc_inner, inner);
    sdf_set_float(s_sdf_loc_outer, outer);
    sdf_set_float(s_sdf_loc_thick, 0.0f);
    sdf_set_float(s_sdf_loc_arc_mid, mid);
    sdf_set_float(s_sdf_loc_arc_half, half_span);
    sdf_set_float(s_sdf_loc_mode, 2.0f);
    DrawRectangleRec((Rectangle){ cx - bounds, cy - bounds,
                                  bounds * 2.0f, bounds * 2.0f },
                     color_from_rgba(r, g, b, a));
    sdf_end();
    return true;
}

static int
sdf_fallback_segments(float radius)
{
    int seg = (int)(radius * 1.1f);
    if (seg < 32)
        seg = 32;
    if (seg > 192)
        seg = 192;
    return seg;
}

void
render_draw_circle(float cx, float cy, float radius,
                   float r, float g, float b, float a)
{
    if (radius <= 0.0f)
        return;
    if (sdf_draw_radial(cx, cy, 0.0f, radius, 0.0f, 360.0f, r, g, b, a))
        return;
    DrawCircleV((Vector2){ cx, cy }, radius, color_from_rgba(r, g, b, a));
}

void
render_draw_circle_lines(float cx, float cy, float radius,
                         float r, float g, float b, float a)
{
    if (radius <= 0.0f)
        return;
    if (sdf_draw_radial(cx, cy, radius - 0.5f, radius + 0.5f,
                        0.0f, 360.0f, r, g, b, a))
        return;
    DrawCircleLinesV((Vector2){ cx, cy }, radius, color_from_rgba(r, g, b, a));
}

void
render_draw_ring(float cx, float cy, float inner, float outer,
                 float start_angle, float end_angle,
                 float r, float g, float b, float a)
{
    if (sdf_draw_radial(cx, cy, inner, outer, start_angle, end_angle,
                        r, g, b, a))
        return;
    if (start_angle == end_angle)
        return;
    if (end_angle < start_angle) {
        float tmp = start_angle;
        start_angle = end_angle;
        end_angle = tmp;
    }
    if (outer < inner) {
        float tmp = outer;
        outer = inner;
        inner = tmp;
    }
    DrawRing((Vector2){ cx, cy }, inner, outer, start_angle, end_angle,
             sdf_fallback_segments(outer), color_from_rgba(r, g, b, a));
}

void
render_draw_circle_sector(float cx, float cy, float radius,
                          float start_angle, float end_angle,
                          float r, float g, float b, float a)
{
    if (radius <= 0.0f)
        return;
    if (sdf_draw_radial(cx, cy, 0.0f, radius, start_angle, end_angle,
                        r, g, b, a))
        return;
    if (start_angle == end_angle)
        return;
    if (end_angle < start_angle) {
        float tmp = start_angle;
        start_angle = end_angle;
        end_angle = tmp;
    }
    DrawCircleSector((Vector2){ cx, cy }, radius, start_angle, end_angle,
                     sdf_fallback_segments(radius),
                     color_from_rgba(r, g, b, a));
}

void
render_draw_rect_lines(float x, float y, float w, float h, float thick,
                       float r, float g, float b, float a)
{
    DrawRectangleLinesEx((Rectangle){ x, y, w, h }, thick,
                         color_from_rgba(r, g, b, a));
}

void
render_draw_line(float x1, float y1, float x2, float y2, float thick,
                 float r, float g, float b, float a)
{
    DrawLineEx((Vector2){ x1, y1 }, (Vector2){ x2, y2 }, thick,
               color_from_rgba(r, g, b, a));
}

void
render_draw_rect_rounded(float x, float y, float w, float h, float radius,
                         float r, float g, float b, float a)
{
    float min_dim, roundness;

    if (sdf_draw_box(x, y, w, h, radius, 0.0f, false, r, g, b, a))
        return;
    min_dim = w < h ? w : h;
    roundness = min_dim > 0.0f ? (2.0f * radius) / min_dim : 0.0f;
    if (roundness > 1.0f)
        roundness = 1.0f;
    DrawRectangleRounded((Rectangle){ x, y, w, h }, roundness, 16,
                         color_from_rgba(r, g, b, a));
}

void
render_draw_rect_rounded_lines(float x, float y, float w, float h,
                               float radius, float thick,
                               float r, float g, float b, float a)
{
    float min_dim, roundness;

    if (sdf_draw_box(x, y, w, h, radius, thick, true, r, g, b, a))
        return;
    min_dim = w < h ? w : h;
    roundness = min_dim > 0.0f ? (2.0f * radius) / min_dim : 0.0f;
    if (roundness > 1.0f)
        roundness = 1.0f;
    DrawRectangleRoundedLinesEx((Rectangle){ x, y, w, h }, roundness, 16,
                                thick, color_from_rgba(r, g, b, a));
}

void
render_begin_scissor(int x, int y, int w, int h)
{
    BeginScissorMode(x, y, w, h);
}

void
render_end_scissor(void)
{
    EndScissorMode();
}

static void
draw_text_with(Font font, const char *text, float x, float y,
               float scale, Color color)
{
    int size = render_font_size(scale);

    DrawTextEx(font, text, (Vector2){ floorf(x), floorf(y) },
               (float)size, render_font_spacing(size), color);
}

void
render_draw_text(const char *text, float x, float y,
                 float scale, float r, float g, float b, float a)
{
    if (!text) return;
    draw_text_with(s_ui_font.texture.id ? s_ui_font : GetFontDefault(),
                   text, x, y, scale, color_from_rgba(r, g, b, a));
}

void
render_draw_text_bold(const char *text, float x, float y,
                      float scale, float r, float g, float b, float a)
{
    if (!text) return;
    draw_text_with(s_ui_font_bold.texture.id ? s_ui_font_bold
                                            : (s_ui_font.texture.id
                                                   ? s_ui_font
                                                   : GetFontDefault()),
                   text, x, y, scale, color_from_rgba(r, g, b, a));
}

static void
draw_text_clipped_with(Font font, const char *text, float x, float y,
                       float scale, float max_w, Color color)
{
    if (!text || !text[0] || max_w <= 0.0f)
        return;
    int size = render_font_size(scale);
    float spacing = render_font_spacing(size);
    Vector2 sz = MeasureTextEx(font, text, (float)size, spacing);

    if (sz.x <= max_w) {
        DrawTextEx(font, text, (Vector2){ floorf(x), floorf(y) },
                   (float)size, spacing, color);
        return;
    }

    /* P3-S5: pseudo-locale overflow check (dev-only). */
    if (shell_strings_pseudo_enabled()) {
        static int clip_logs;
        if (clip_logs < 40) {
            clip_logs++;
            PLAYOS_LOG_W("shell",
                         "pseudo-locale clip: %.1f > %.1f",
                         (double)sz.x, (double)max_w);
        }
    }

    char buf[192];
    const char *dots = shell_str(SHELL_STR_ELLIPSIS);
    size_t dlen = strlen(dots);
    size_t len = strlen(text);

    if (dlen > 3)
        dlen = 3;
    if (len >= sizeof(buf) - dlen - 1)
        len = sizeof(buf) - dlen - 1;
    memcpy(buf, text, len);

    while (len > 0) {
        buf[len] = '\0';
        memcpy(buf + len, dots, dlen);
        buf[len + dlen] = '\0';
        sz = MeasureTextEx(font, buf, (float)size, spacing);
        if (sz.x <= max_w)
            break;
        len--;
        /* Do not split a UTF-8 continuation sequence. */
        while (len > 0 && ((unsigned char)buf[len] & 0xC0) == 0x80)
            len--;
    }
    buf[len] = '\0';
    if (len > 0) {
        memcpy(buf + len, dots, dlen);
        buf[len + dlen] = '\0';
    }
    DrawTextEx(font, buf, (Vector2){ floorf(x), floorf(y) },
               (float)size, spacing, color);
}

void
render_draw_text_clipped(const char *text, float x, float y, float scale,
                         float max_w, float r, float g, float b, float a)
{
    Font font = s_ui_font.texture.id ? s_ui_font : GetFontDefault();
    draw_text_clipped_with(font, text, x, y, scale, max_w,
                           color_from_rgba(r, g, b, a));
}

void
render_draw_text_bold_clipped(const char *text, float x, float y, float scale,
                              float max_w, float r, float g, float b, float a)
{
    Font font = s_ui_font_bold.texture.id ? s_ui_font_bold
               : (s_ui_font.texture.id ? s_ui_font : GetFontDefault());
    draw_text_clipped_with(font, text, x, y, scale, max_w,
                           color_from_rgba(r, g, b, a));
}

static Font
font_for_face(int face)
{
    Font f = { 0 };
    switch (face) {
    case RENDER_FONT_BODY:          f = s_login_body; break;
    case RENDER_FONT_BODY_MEDIUM:   f = s_login_body_medium; break;
    case RENDER_FONT_DISPLAY:       f = s_login_display; break;
    case RENDER_FONT_DISPLAY_SEMIBOLD: f = s_login_display_semibold; break;
    case RENDER_FONT_MONO:          f = s_login_mono; break;
    default: break;
    }
    if (f.texture.id != 0)
        return f;
    if (face == RENDER_FONT_DISPLAY || face == RENDER_FONT_DISPLAY_SEMIBOLD) {
        if (s_ui_font_bold.texture.id != 0)
            return s_ui_font_bold;
    }
    if (s_ui_font.texture.id != 0)
        return s_ui_font;
    return GetFontDefault();
}

void
render_draw_text_face(int face, const char *text, float x, float y,
                      float scale, float r, float g, float b, float a)
{
    if (!text)
        return;
    draw_text_with(font_for_face(face), text, x, y, scale,
                   color_from_rgba(r, g, b, a));
}

void
render_draw_text_face_clipped(int face, const char *text, float x, float y,
                              float scale, float max_w,
                              float r, float g, float b, float a)
{
    draw_text_clipped_with(font_for_face(face), text, x, y, scale, max_w,
                           color_from_rgba(r, g, b, a));
}

float
render_text_width_face(int face, const char *text, float scale)
{
    if (!text)
        return 0.0f;
    int sz = render_font_size(scale);
    Vector2 size = MeasureTextEx(font_for_face(face), text, (float)sz,
                                 render_font_spacing(sz));
    return size.x;
}

/* ── Gradient text ────────────────────────────────────────────────────────
 * Draws a string with the white glyph atlas recolored by a vertical gradient
 * (bottom color → top color). The gradient spans the full string using
 * gl_FragCoord, so it reads as one continuous word rather than per-glyph
 * tints. Falls back to a solid mid-tone if the shader fails to compile. */
static Shader s_gradient_shader = { 0 };
static bool   s_gradient_ready = false;
static bool   s_gradient_tried = false;
static int    s_gradient_loc_bottom = -1;
static int    s_gradient_loc_top    = -1;
static int    s_gradient_loc_range  = -1;

static const char *s_gradient_vs =
    "#version 100\n"
    "attribute vec3 vertexPosition;\n"
    "attribute vec2 vertexTexCoord;\n"
    "attribute vec4 vertexColor;\n"
    "uniform mat4 mvp;\n"
    "varying vec2 fragTexCoord;\n"
    "varying vec4 fragColor;\n"
    "void main() {\n"
    "    fragTexCoord = vertexTexCoord;\n"
    "    fragColor = vertexColor;\n"
    "    gl_Position = mvp * vec4(vertexPosition, 1.0);\n"
    "}\n";

static const char *s_gradient_fs =
    "#version 100\n"
    "precision mediump float;\n"
    "varying vec2 fragTexCoord;\n"
    "varying vec4 fragColor;\n"
    "uniform sampler2D texture0;\n"
    "uniform vec4 gradientBottom;\n"
    "uniform vec4 gradientTop;\n"
    "uniform vec2 gradientRange;\n"
    "void main() {\n"
    "    float a = texture2D(texture0, fragTexCoord).a;\n"
    "    float span = max(gradientRange.y - gradientRange.x, 1.0);\n"
    "    float t = clamp((gl_FragCoord.y - gradientRange.x) / span, 0.0, 1.0);\n"
    "    vec3 c = mix(gradientBottom.rgb, gradientTop.rgb, t);\n"
    "    gl_FragColor = vec4(c, a * fragColor.a);\n"
    "}\n";

static void
gradient_shader_init(void)
{
    if (s_gradient_tried)
        return;
    s_gradient_tried = true;

    s_gradient_shader = LoadShaderFromMemory(s_gradient_vs, s_gradient_fs);
    if (s_gradient_shader.id == 0) {
        PLAYOS_LOG_W("shell", "gradient text shader failed — using solid fallback");
        return;
    }
    s_gradient_loc_bottom = GetShaderLocation(s_gradient_shader, "gradientBottom");
    s_gradient_loc_top    = GetShaderLocation(s_gradient_shader, "gradientTop");
    s_gradient_loc_range  = GetShaderLocation(s_gradient_shader, "gradientRange");
    {
        int locs[3] = {
            s_gradient_loc_bottom, s_gradient_loc_top, s_gradient_loc_range
        };

        if (!render_uniforms_valid(locs, 3)) {
            PLAYOS_LOG_W("shell",
                         "gradient text shader missing uniforms — using solid fallback");
            UnloadShader(s_gradient_shader);
            s_gradient_shader.id = 0;
            return;
        }
    }
    s_gradient_ready = true;
}

void
render_draw_text_gradient(const char *text, float x, float y, float scale,
                          float bottom_r, float bottom_g, float bottom_b,
                          float top_r, float top_g, float top_b)
{
    if (!text) return;

    float fontSize = (float)render_font_size(scale);
    float spacing  = render_font_spacing((int)fontSize);
    Font font = s_ui_font.texture.id ? s_ui_font : GetFontDefault();

    gradient_shader_init();
    if (!s_gradient_ready) {
        render_draw_text(text, x, y, scale,
                         (bottom_r + top_r) * 0.5f,
                         (bottom_g + top_g) * 0.5f,
                         (bottom_b + top_b) * 0.5f, 1.0f);
        return;
    }

    /* gl_FragCoord origin is bottom-left; raylib screen origin is top-left. */
    int   sh        = GetScreenHeight();
    float gl_bottom = (float)sh - (y + fontSize);
    float gl_top    = (float)sh - y;
    float bottom[4] = { bottom_r, bottom_g, bottom_b, 1.0f };
    float top[4]    = { top_r, top_g, top_b, 1.0f };
    float range[2]  = { gl_bottom,
                        gl_bottom + render_gradient_range_span(gl_bottom,
                                                               gl_top) };

    SetShaderValue(s_gradient_shader, s_gradient_loc_bottom, bottom, SHADER_UNIFORM_VEC4);
    SetShaderValue(s_gradient_shader, s_gradient_loc_top,    top,    SHADER_UNIFORM_VEC4);
    SetShaderValue(s_gradient_shader, s_gradient_loc_range,  range,  SHADER_UNIFORM_VEC2);

    BeginShaderMode(s_gradient_shader);
    DrawTextEx(font, text, (Vector2){ x, y }, fontSize, spacing, WHITE);
    EndShaderMode();
}

void
render_screen_dims(int *w, int *h)
{
    if (w) *w = GetScreenWidth();
    if (h) *h = GetScreenHeight();
}

float
render_text_width(const char *text, float scale)
{
    if (!text) return 0.0f;

    int sz = render_font_size(scale);
    Font font = s_ui_font.texture.id ? s_ui_font : GetFontDefault();
    Vector2 size = MeasureTextEx(font, text, (float)sz, render_font_spacing(sz));
    return size.x;
}

float
render_text_width_bold(const char *text, float scale)
{
    if (!text) return 0.0f;

    int sz = render_font_size(scale);
    Font font = s_ui_font_bold.texture.id ? s_ui_font_bold
             : (s_ui_font.texture.id ? s_ui_font : GetFontDefault());
    Vector2 size = MeasureTextEx(font, text, (float)sz, render_font_spacing(sz));
    return size.x;
}

static Font
load_first_font(const char *const *paths, size_t count)
{
    for (size_t i = 0; i < count; i++) {
        if (FileExists(paths[i])) {
            Font f = LoadFontEx(paths[i], 96, k_shell_font_codepoints,
                                SHELL_FONT_CODEPOINT_COUNT);
            if (f.texture.id != 0)
                PLAYOS_LOG_I("shell", "loaded font: %s", paths[i]);
            return f;
        }
    }
    return (Font){ 0 };
}

#define FONT_PATHS(name) \
    { "/usr/share/playos-shell/assets/fonts/" name ".ttf", \
      "assets/fonts/" name ".ttf", name ".ttf" }

static const char *const k_inter_reg[] = FONT_PATHS("Inter-Regular");
static const char *const k_inter_semi[] = FONT_PATHS("Inter-SemiBold");
static const char *const k_ubuntu_reg[] = FONT_PATHS("Ubuntu-derivative-PlayOS-Regular");
static const char *const k_ubuntu_med[] = FONT_PATHS("Ubuntu-derivative-PlayOS-Medium");
static const char *const k_grotesk_bold[] = FONT_PATHS("SpaceGrotesk-Bold");
static const char *const k_grotesk_semi[] = FONT_PATHS("SpaceGrotesk-SemiBold");
static const char *const k_space_mono[] = FONT_PATHS("SpaceMono-Regular");
static const char *const k_plex_reg[] = FONT_PATHS("PlayOSSans-Regular");
static const char *const k_plex_med[] = FONT_PATHS("PlayOSSans-Medium");
static const char *const k_plex_semi[] = FONT_PATHS("PlayOSSans-SemiBold");
static const char *const k_plex_mono[] = FONT_PATHS("PlayOSMono-Regular");
static const char *const k_fallback_reg[] = {
    "/usr/share/playos-shell/assets/Silkscreen-Regular.ttf",
    "assets/Silkscreen-Regular.ttf", "Silkscreen-Regular.ttf"
};
static const char *const k_fallback_bold[] = {
    "/usr/share/playos-shell/assets/Silkscreen-Bold.ttf",
    "assets/Silkscreen-Bold.ttf", "Silkscreen-Bold.ttf"
};

static char s_font_family_loaded[16];
static int  s_fonts_ready;

#define N_OF(a) (sizeof(a) / sizeof((a)[0]))

static int
font_paths_exist(const char *const *paths, size_t n)
{
    for (size_t i = 0; i < n; i++)
        if (FileExists(paths[i]))
            return 1;
    return 0;
}

static Font
load_family_face(const char *const *paths, size_t n,
                 const char *const *fallback, size_t fn,
                 const char *const *legacy, size_t ln)
{
    Font f = load_first_font(paths, n);
    if (f.texture.id == 0)
        f = load_first_font(fallback, fn);
    if (f.texture.id == 0)
        f = load_first_font(legacy, ln);
    return f;
}

int
render_font_family_available(const char *id)
{
    if (!id || strcmp(id, "default") == 0)
        return font_paths_exist(k_inter_reg, N_OF(k_inter_reg)) &&
               font_paths_exist(k_ubuntu_reg, N_OF(k_ubuntu_reg)) &&
               font_paths_exist(k_grotesk_bold, N_OF(k_grotesk_bold));
    if (strcmp(id, "inter") == 0)
        return font_paths_exist(k_inter_reg, N_OF(k_inter_reg)) &&
               font_paths_exist(k_inter_semi, N_OF(k_inter_semi));
    if (strcmp(id, "ubuntu") == 0)
        return font_paths_exist(k_ubuntu_reg, N_OF(k_ubuntu_reg)) &&
               font_paths_exist(k_ubuntu_med, N_OF(k_ubuntu_med));
    if (strcmp(id, "plex") == 0)
        return font_paths_exist(k_plex_reg, N_OF(k_plex_reg)) &&
               font_paths_exist(k_plex_med, N_OF(k_plex_med)) &&
               font_paths_exist(k_plex_semi, N_OF(k_plex_semi)) &&
               font_paths_exist(k_plex_mono, N_OF(k_plex_mono));
    return 0;
}

static void
render_font_unload_all(void)
{
    Font *faces[] = {
        &s_ui_font, &s_ui_font_bold, &s_login_body,
        &s_login_body_medium, &s_login_display,
        &s_login_display_semibold, &s_login_mono
    };
    for (size_t i = 0; i < N_OF(faces); i++) {
        if (faces[i]->texture.id != 0)
            UnloadFont(*faces[i]);
        memset(faces[i], 0, sizeof(*faces[i]));
    }
}

static void
render_font_load_family(const char *id)
{
    const char *const *ui_reg = k_inter_reg;
    const char *const *ui_bold = k_inter_semi;
    const char *const *body = k_ubuntu_reg;
    const char *const *body_med = k_ubuntu_med;
    const char *const *disp = k_grotesk_bold;
    const char *const *disp_semi = k_grotesk_semi;
    const char *const *mono = k_space_mono;

    if (!id || strcmp(id, "default") == 0) {
        /* Stitch mix: Inter classic UI, Ubuntu body, Space Grotesk display. */
    } else if (strcmp(id, "inter") == 0) {
        ui_reg = k_inter_reg;
        ui_bold = k_inter_semi;
        body = k_inter_reg;
        body_med = k_inter_semi;
        disp = k_inter_semi;
        disp_semi = k_inter_semi;
        mono = k_space_mono;
    } else if (strcmp(id, "ubuntu") == 0) {
        ui_reg = k_ubuntu_reg;
        ui_bold = k_ubuntu_med;
        body = k_ubuntu_reg;
        body_med = k_ubuntu_med;
        disp = k_ubuntu_med;
        disp_semi = k_ubuntu_med;
        mono = k_space_mono;
    } else if (strcmp(id, "plex") == 0) {
        ui_reg = k_plex_reg;
        ui_bold = k_plex_semi;
        body = k_plex_reg;
        body_med = k_plex_med;
        disp = k_plex_semi;
        disp_semi = k_plex_semi;
        mono = k_plex_mono;
    }

    s_ui_font = load_family_face(ui_reg, N_OF(k_inter_reg),
                                 k_inter_reg, N_OF(k_inter_reg),
                                 k_fallback_reg, N_OF(k_fallback_reg));
    if (s_ui_font.texture.id == 0) {
        PLAYOS_LOG_W("shell", "UI font not found - using raylib default");
        return;
    }
    s_ui_font_bold = load_family_face(ui_bold, N_OF(k_inter_semi),
                                      k_inter_semi, N_OF(k_inter_semi),
                                      k_fallback_bold, N_OF(k_fallback_bold));
    s_login_body = load_family_face(body, N_OF(k_inter_reg),
                                    k_ubuntu_reg, N_OF(k_ubuntu_reg),
                                    k_fallback_reg, N_OF(k_fallback_reg));
    s_login_body_medium = load_family_face(body_med, N_OF(k_inter_reg),
                                           k_ubuntu_med, N_OF(k_ubuntu_med),
                                           k_fallback_reg,
                                           N_OF(k_fallback_reg));
    s_login_display = load_family_face(disp, N_OF(k_inter_reg),
                                       k_grotesk_bold, N_OF(k_grotesk_bold),
                                       k_fallback_bold,
                                       N_OF(k_fallback_bold));
    s_login_display_semibold = load_family_face(disp_semi, N_OF(k_inter_reg),
                                                k_grotesk_semi,
                                                N_OF(k_grotesk_semi),
                                                k_fallback_bold,
                                                N_OF(k_fallback_bold));
    s_login_mono = load_family_face(mono, N_OF(k_space_mono),
                                    k_space_mono, N_OF(k_space_mono),
                                    k_fallback_reg, N_OF(k_fallback_reg));
}

void
render_font_init(void)
{
    if (s_fonts_ready)
        return;
    render_font_load_family(shell_font_id());
    snprintf(s_font_family_loaded, sizeof(s_font_family_loaded), "%s",
             shell_font_id());
    s_fonts_ready = 1;
}

void
render_font_sync_family(void)
{
    const char *want = shell_font_id();

    if (!s_fonts_ready) {
        render_font_init();
        return;
    }
    if (strcmp(want, s_font_family_loaded) == 0)
        return;
    render_font_unload_all();
    render_font_load_family(want);
    snprintf(s_font_family_loaded, sizeof(s_font_family_loaded), "%s", want);
    PLAYOS_LOG_I("shell", "font family -> %s", want);
}
