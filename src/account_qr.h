/* SPDX-License-Identifier: MIT */
/* account_qr.h — account-link QR URL and encoding helpers (MIT)
 *
 * Pure helpers so the Account screen QR path can be host-tested without
 * raylib. QR generation uses the vendored Nayuki qrcodegen C library.
 */
#ifndef PLAYOS_ACCOUNT_QR_H
#define PLAYOS_ACCOUNT_QR_H

#include <stddef.h>

#define ACCOUNT_QR_BUF_MAX 4000

/* Build the device-code activation URL by appending user_code=<code> to
 * the daemon-provided activation URL (handles existing query strings). */
int account_qr_complete_url(char *out, size_t out_sz,
                            const char *base_url, const char *code);

/* Encode `text` into `qr_buf` (at least ACCOUNT_QR_BUF_MAX bytes).
 * Returns 0 and writes the QR module count into *size_out, or -1. */
int account_qr_encode(const char *text, unsigned char *qr_buf,
                      size_t qr_buf_sz, int *size_out);

#endif /* PLAYOS_ACCOUNT_QR_H */
