/* SPDX-License-Identifier: MIT */
/* Host test for the PlayOS GLSL 330 -> GLSL ES 3.00 shader compatibility helper. */
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int fail_alloc = 0;

static void *test_malloc(size_t sz)
{
    if (fail_alloc) return NULL;
    return malloc(sz);
}

#define PLAYOS_SHADER_MALLOC(sz) test_malloc(sz)
#define PLAYOS_SHADER_FREE(ptr)  free(ptr)
#include "playos_shader_compat.h"

static void expect_ok(const char *src, int type, unsigned long body_line,
                      const char *expected_body)
{
    playos_shader_compat_status status = PLAYOS_SHADER_COMPAT_NO_MATCH;
    char header[128];
    int n;
    char *out;

    n = snprintf(header, sizeof(header),
        "#version 300 es\n"
        "precision highp float;\n"
        "precision highp int;\n"
        "#line %lu\n", body_line);
    assert(n > 0 && (size_t)n < sizeof(header));

    out = playos_shader_compat_330(src, type, &status);
    assert(status == PLAYOS_SHADER_COMPAT_TRANSLATED);
    assert(out != NULL);
    assert(strncmp(out, header, (size_t)n) == 0);
    assert(strcmp(out + n, expected_body) == 0);
    PLAYOS_SHADER_FREE(out);
}

static void expect_no_match(const char *src, int type)
{
    playos_shader_compat_status status = PLAYOS_SHADER_COMPAT_TRANSLATED;
    char *out = playos_shader_compat_330(src, type, &status);
    assert(status == PLAYOS_SHADER_COMPAT_NO_MATCH);
    assert(out == NULL);
}

int main(void)
{
    char original[] = "#version 330\nvoid main() {}\n";
    char snapshot[sizeof(original)];

    /* Accepted versions, both shader types, body preserved. */
    expect_ok("#version 330\nvoid main() {}\n", PLAYOS_SHADER_VERTEX, 2,
              "void main() {}\n");
    expect_ok("#version 330 core\nprecision mediump float;\nvoid main() {}\n",
              PLAYOS_SHADER_FRAGMENT, 2, "precision mediump float;\nvoid main() {}\n");
    expect_ok("#version 330\n", PLAYOS_SHADER_VERTEX, 2, "");
    expect_ok("#version 330", PLAYOS_SHADER_FRAGMENT, 2, "");
    expect_ok("#version 330 core // trailing comment\nvoid main() {}\n",
              PLAYOS_SHADER_VERTEX, 2, "void main() {}\n");
    expect_ok("#version 330 /* trailing comment */\nvoid main() {}\n",
              PLAYOS_SHADER_FRAGMENT, 2, "void main() {}\n");

    /* Body bytes (comments, CRLF) preserved verbatim. */
    expect_ok("#version 330\n// body comment\nvoid main() { /* x */ }\n",
              PLAYOS_SHADER_VERTEX, 2, "// body comment\nvoid main() { /* x */ }\n");
    expect_ok("\xEF\xBB\xBF#version 330 core\r\nvoid main() {\r\n}\r\n",
              PLAYOS_SHADER_FRAGMENT, 2, "void main() {\r\n}\r\n");

    /* Leading whitespace, comments and CRLF; line numbers account for them. */
    expect_ok("\n  // lead comment\n/* block\n   comment */\n  #version 330\nvoid main() {}\n",
              PLAYOS_SHADER_VERTEX, 6, "void main() {}\n");
    expect_ok("// lead\r\n/* block */\r\n#version 330 core\r\nvoid main(){}\r\n",
              PLAYOS_SHADER_FRAGMENT, 4, "void main(){}\r\n");

    /* Rejected versions/profiles and malformed inputs. */
    expect_no_match("#version 300 es\nvoid main() {}\n", PLAYOS_SHADER_VERTEX);
    expect_no_match("#version 100\nvoid main() {}\n", PLAYOS_SHADER_VERTEX);
    expect_no_match("#version 330 compatibility\n", PLAYOS_SHADER_VERTEX);
    expect_no_match("#version 400\n", PLAYOS_SHADER_VERTEX);
    expect_no_match("#version 330 core extra\n", PLAYOS_SHADER_FRAGMENT);
    expect_no_match("#version 330 corex\n", PLAYOS_SHADER_FRAGMENT);
    expect_no_match("#version 330core\n", PLAYOS_SHADER_FRAGMENT);
    expect_no_match("#version 33\n", PLAYOS_SHADER_VERTEX);
    expect_no_match("#version\n", PLAYOS_SHADER_VERTEX);
    expect_no_match("#version 330\n", 99);
    expect_no_match("// #version 330\n#version 300 es\n", PLAYOS_SHADER_VERTEX);
    expect_no_match("/* #version 330 */\n", PLAYOS_SHADER_VERTEX);
    expect_no_match("/* unterminated\n#version 330\n", PLAYOS_SHADER_VERTEX);
    expect_no_match("void main() {}\n", PLAYOS_SHADER_VERTEX);
    expect_no_match("", PLAYOS_SHADER_VERTEX);
    expect_no_match(NULL, PLAYOS_SHADER_VERTEX);
    expect_no_match("#version 330\n", 0);

    /* NULL status pointer is allowed. */
    {
        char *out = playos_shader_compat_330("#version 330\nvoid main() {}\n",
                                             PLAYOS_SHADER_VERTEX, NULL);
        assert(out != NULL);
        PLAYOS_SHADER_FREE(out);
    }

    /* Original source is untouched. */
    memcpy(snapshot, original, sizeof(original));
    expect_ok(original, PLAYOS_SHADER_VERTEX, 2, "void main() {}\n");
    assert(memcmp(original, snapshot, sizeof(original)) == 0);

    /* Allocation failure reports OOM and does not read/crash; recovers after. */
    fail_alloc = 1;
    {
        playos_shader_compat_status status = PLAYOS_SHADER_COMPAT_NO_MATCH;
        char *out = playos_shader_compat_330("#version 330\nvoid main() {}\n",
                                             PLAYOS_SHADER_VERTEX, &status);
        assert(status == PLAYOS_SHADER_COMPAT_OOM);
        assert(out == NULL);
    }
    fail_alloc = 0;
    expect_ok("#version 330\nvoid main() {}\n", PLAYOS_SHADER_VERTEX, 2,
              "void main() {}\n");

    printf("test_shader_compat: ok\n");
    return 0;
}
