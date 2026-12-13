/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef GCMD_RESPONSE_H
#define GCMD_RESPONSE_H

#include <stddef.h>
#include <stdint.h>
#include <string.h>

/* A07: observed GCMD frame, with 1..8 hex digits for the uint32 domain.
   On any failure leave *value untouched. No implicit truncation or masking. */
static inline int gcmd_parse_throttled(const unsigned char *buf, size_t n,
                                      uint32_t *value)
{
    static const unsigned char status_ok[4] = {0};
    static const char prefix[] = "throttled=0x";
    const size_t first = 4 + sizeof(prefix) - 1;
    uint32_t v = 0;

    if (!buf || !value || n < first + 2 || n > first + 9)
        return 1;
    if (memcmp(buf, status_ok, sizeof(status_ok)) != 0 ||
        memcmp(buf + 4, prefix, sizeof(prefix) - 1) != 0 ||
        buf[n - 1] != 0)
        return 1;
    for (size_t i = first; i < n - 1; i++) {
        unsigned char c = buf[i];
        unsigned int digit;
        if (c >= '0' && c <= '9')
            digit = c - '0';
        else if (c >= 'a' && c <= 'f')
            digit = c - 'a' + 10;
        else if (c >= 'A' && c <= 'F')
            digit = c - 'A' + 10;
        else
            return 1;
        v = (v << 4) | digit;
    }
    *value = v;
    return 0;
}
#endif
