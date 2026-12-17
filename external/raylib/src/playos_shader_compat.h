/**********************************************************************************************
*
*   playos_shader_compat.h — PlayOS GLSL 330 -> GLSL ES 3.00 compatibility helper
*
*   PlayOS builds raylib against EGL + OpenGL ES 3.0. Upstream raylib examples and
*   ports commonly ship desktop GLSL 330 shaders. This header-only helper translates
*   the shader header (#version 330 / #version 330 core) to GLSL ES 3.00, injects
*   the default float/int precision declarations GLSL ES requires, and preserves the
*   original line numbering for diagnostics with #line.
*
*   It is GL-free and raylib-free so the host test can compile it standalone. The
*   caller owns the returned buffer and must free it with PLAYOS_SHADER_FREE().
*
**********************************************************************************************/

#ifndef PLAYOS_SHADER_COMPAT_H
#define PLAYOS_SHADER_COMPAT_H

#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef PLAYOS_SHADER_MALLOC
    #define PLAYOS_SHADER_MALLOC(sz) malloc(sz)
#endif
#ifndef PLAYOS_SHADER_FREE
    #define PLAYOS_SHADER_FREE(ptr)  free(ptr)
#endif

#define PLAYOS_SHADER_VERTEX    1
#define PLAYOS_SHADER_FRAGMENT  2

typedef enum {
    PLAYOS_SHADER_COMPAT_NO_MATCH = 0,    /* not a supported GLSL 330 source */
    PLAYOS_SHADER_COMPAT_TRANSLATED = 1,  /* result is allocated; caller frees */
    PLAYOS_SHADER_COMPAT_OOM = -1         /* allocation failed; result is NULL */
} playos_shader_compat_status;

static inline int playos_shader_compat__is_hspace(char c)
{
    return (c == ' ' || c == '\t' || c == '\v' || c == '\f');
}

static inline char *playos_shader_compat_330(const char *src, int shader_type,
                                             playos_shader_compat_status *status)
{
    const char *p;
    size_t line = 1;
    size_t body_line;
    const char *body;
    const char *q;
    const char *digits;
    size_t digit_count;
    char header[128];
    int header_len;
    size_t body_len;
    size_t total;
    char *out;

    if (status != NULL) *status = PLAYOS_SHADER_COMPAT_NO_MATCH;

    if (src == NULL) return NULL;
    if (shader_type != PLAYOS_SHADER_VERTEX &&
        shader_type != PLAYOS_SHADER_FRAGMENT) return NULL;

    p = src;

    /* Optional UTF-8 BOM at the very start. */
    if ((unsigned char)p[0] == 0xEF &&
        (unsigned char)p[1] == 0xBB &&
        (unsigned char)p[2] == 0xBF) {
        p += 3;
    }

    /* Skip whitespace and comments before the #version directive. */
    for (;;) {
        if (*p == '\0') return NULL;
        if (*p == '\r') {
            p++;
            if (*p == '\n') p++;
            line++;
            continue;
        }
        if (*p == '\n') {
            p++;
            line++;
            continue;
        }
        if (playos_shader_compat__is_hspace(*p)) {
            p++;
            continue;
        }
        if (p[0] == '/' && p[1] == '/') {
            p += 2;
            while (*p != '\0' && *p != '\n' && *p != '\r') p++;
            continue;
        }
        if (p[0] == '/' && p[1] == '*') {
            p += 2;
            while (*p != '\0' && !(p[0] == '*' && p[1] == '/')) {
                if (*p == '\n') line++;
                p++;
            }
            if (*p == '\0') return NULL; /* unterminated block comment */
            p += 2;
            continue;
        }
        break;
    }

    if (strncmp(p, "#version", 8) != 0) return NULL;
    q = p + 8;
    if (!playos_shader_compat__is_hspace(*q)) return NULL;
    while (playos_shader_compat__is_hspace(*q)) q++;

    digits = q;
    while (*q >= '0' && *q <= '9') q++;
    digit_count = (size_t)(q - digits);
    if (digit_count != 3 || memcmp(digits, "330", 3) != 0) return NULL;

    /* After the version number: whitespace, newline, EOF, or a comment. */
    if (*q != '\0' && *q != '\n' && *q != '\r' &&
        !playos_shader_compat__is_hspace(*q) &&
        !(q[0] == '/' && (q[1] == '/' || q[1] == '*'))) {
        return NULL;
    }

    while (playos_shader_compat__is_hspace(*q)) q++;

    /* Optional profile: only bare 330 or 330 core are accepted. */
    if (*q != '\0' && *q != '\n' && *q != '\r' &&
        !(q[0] == '/' && (q[1] == '/' || q[1] == '*'))) {
        if (strncmp(q, "core", 4) != 0) return NULL;
        if (q[4] != '\0' && q[4] != '\n' && q[4] != '\r' &&
            !playos_shader_compat__is_hspace(q[4]) &&
            !(q[4] == '/' && (q[5] == '/' || q[5] == '*'))) {
            return NULL;
        }
        q += 4;
    }

    /* Trailing whitespace and comments on the directive line. */
    for (;;) {
        while (playos_shader_compat__is_hspace(*q)) q++;
        if (q[0] == '/' && q[1] == '/') {
            q += 2;
            while (*q != '\0' && *q != '\n' && *q != '\r') q++;
            continue;
        }
        if (q[0] == '/' && q[1] == '*') {
            q += 2;
            while (*q != '\0' && !(q[0] == '*' && q[1] == '/')) {
                if (*q == '\n') line++;
                q++;
            }
            if (*q == '\0') return NULL; /* unterminated block comment */
            q += 2;
            continue;
        }
        break;
    }

    /* Consume the directive's line ending; body starts on the next line. */
    if (*q == '\r') {
        q++;
        if (*q == '\n') q++;
        line++;
        body = q;
        body_line = line;
    } else if (*q == '\n') {
        q++;
        line++;
        body = q;
        body_line = line;
    } else if (*q == '\0') {
        body = q;
        body_line = line + 1;
    } else {
        return NULL; /* unsupported trailing tokens (e.g. compatibility) */
    }

    header_len = snprintf(header, sizeof(header),
        "#version 300 es\n"
        "precision highp float;\n"
        "precision highp int;\n"
        "#line %lu\n",
        (unsigned long)body_line);
    if (header_len < 0 || (size_t)header_len >= sizeof(header)) {
        if (status != NULL) *status = PLAYOS_SHADER_COMPAT_OOM;
        return NULL;
    }

    body_len = strlen(body);
    if (body_len > (size_t)-1 - (size_t)header_len - 1) {
        if (status != NULL) *status = PLAYOS_SHADER_COMPAT_OOM;
        return NULL;
    }
    total = (size_t)header_len + body_len + 1;

    out = (char *)PLAYOS_SHADER_MALLOC(total);
    if (out == NULL) {
        if (status != NULL) *status = PLAYOS_SHADER_COMPAT_OOM;
        return NULL;
    }

    memcpy(out, header, (size_t)header_len);
    memcpy(out + header_len, body, body_len + 1);

    if (status != NULL) *status = PLAYOS_SHADER_COMPAT_TRANSLATED;
    return out;
}

#endif /* PLAYOS_SHADER_COMPAT_H */
