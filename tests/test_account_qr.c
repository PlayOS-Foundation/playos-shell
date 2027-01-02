/* SPDX-License-Identifier: MIT */
/* test_account_qr.c — host tests for account-link QR URL/encoding helpers. */
#include "account_qr.h"
#include "qr_codegen.h"

#include <stdio.h>
#include <string.h>

static int failures;
#define CHECK(cond, msg) do { \
    if (!(cond)) { \
        fprintf(stderr, "FAIL: %s (%s:%d)\n", msg, __FILE__, __LINE__); \
        failures++; \
    } \
} while (0)

int main(void)
{
    char url[256];
    unsigned char qr[ACCOUNT_QR_BUF_MAX];
    int size = 0;

    CHECK(account_qr_complete_url(url, sizeof(url),
                                  "https://auth.playos.dev/activate",
                                  "ABCD-EFGH") == 0 &&
          strcmp(url, "https://auth.playos.dev/activate?user_code=ABCD-EFGH") == 0,
          "complete URL appends ?user_code");
    CHECK(account_qr_complete_url(url, sizeof(url),
                                  "https://auth.playos.dev/activate?x=1",
                                  "ABCD-EFGH") == 0 &&
          strcmp(url, "https://auth.playos.dev/activate?x=1&user_code=ABCD-EFGH") == 0,
          "complete URL appends &user_code");
    CHECK(account_qr_complete_url(url, 12, "https://x", "ABCD") != 0,
          "short URL buffer rejected");
    CHECK(account_qr_complete_url(url, sizeof(url), "", "ABCD") != 0,
          "empty base URL rejected");
    CHECK(account_qr_complete_url(url, sizeof(url), "https://x", "") != 0,
          "empty code rejected");

    CHECK(account_qr_encode("https://auth.playos.dev/activate?user_code=ABCD-EFGH",
                            qr, sizeof(qr), &size) == 0 &&
          size >= 21 && size <= 177, "QR encodes device URL");
    if (size >= 21) {
        CHECK(qrcodegen_getModule(qr, 0, 0), "QR finder top-left dark");
        CHECK(!qrcodegen_getModule(qr, 1, 1), "QR top-left separator/light");
        CHECK(qrcodegen_getModule(qr, size - 1, 0), "QR finder top-right dark");
        CHECK(qrcodegen_getModule(qr, 0, size - 1), "QR finder bottom-left dark");
        CHECK(qrcodegen_getModule(qr, 0, 3) && qrcodegen_getModule(qr, 3, 0),
              "QR finder edges dark");
    }
    {
        char long_url[240];
        memset(long_url, 'a', sizeof(long_url) - 1);
        long_url[0] = 'h';
        long_url[sizeof(long_url) - 1] = '\0';
        CHECK(account_qr_encode(long_url, qr, sizeof(qr), &size) == 0 &&
              size >= 21, "QR encodes long URL");
    }
    CHECK(account_qr_encode("", qr, sizeof(qr), &size) != 0,
          "empty QR text rejected");
    CHECK(account_qr_encode("x", qr, 10, &size) != 0,
          "small QR buffer rejected");

    if (failures) {
        fprintf(stderr, "test_account_qr: %d failure(s)\n", failures);
        return 1;
    }
    puts("test_account_qr: OK");
    return 0;
}
