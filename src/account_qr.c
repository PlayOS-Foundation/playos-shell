/* account_qr.c — account-link QR URL and encoding helpers (Sprint feature)
 *
 * SPDX-License-Identifier: MIT
 */
#include "account_qr.h"
#include "qr_codegen.h"

#include <stdio.h>
#include <string.h>

int
account_qr_complete_url(char *out, size_t out_sz,
                        const char *base_url, const char *code)
{
    const char *sep;
    int need;

    if (!out || out_sz == 0 || !base_url || !base_url[0] ||
        !code || !code[0])
        return -1;
    if (strstr(base_url, "user_code=") != NULL) {
        if (strlen(base_url) + 1 > out_sz)
            return -1;
        snprintf(out, out_sz, "%s", base_url);
        return 0;
    }
    sep = strchr(base_url, '?') ? "&" : "?";
    need = snprintf(out, out_sz, "%s%suser_code=%s", base_url, sep, code);
    if (need < 0 || (size_t)need >= out_sz)
        return -1;
    return 0;
}

int
account_qr_encode(const char *text, unsigned char *qr_buf,
                  size_t qr_buf_sz, int *size_out)
{
    unsigned char temp[qrcodegen_BUFFER_LEN_MAX];

    if (!text || !text[0] || !qr_buf || qr_buf_sz < qrcodegen_BUFFER_LEN_MAX ||
        !size_out)
        return -1;
    if (!qrcodegen_encodeText(text, temp, qr_buf, qrcodegen_Ecc_MEDIUM,
                              qrcodegen_VERSION_MIN, qrcodegen_VERSION_MAX,
                              qrcodegen_Mask_AUTO, true))
        return -1;
    *size_out = qrcodegen_getSize(qr_buf);
    if (*size_out < 21 || *size_out > 177)
        return -1;
    return 0;
}
