/* SPDX-License-Identifier: GPL-2.0-only */
#include "../gcmd-response.h"
#include <inttypes.h>
#include <stdio.h>

#define FRAME "\0\0\0\0" "throttled=0x"
#define CASE(name, bytes, ok, val) {name, (const unsigned char *)(bytes), sizeof(bytes), ok, val}

struct test_case {
    const char *name;
    const unsigned char *buf;
    size_t len;
    int ok;
    uint32_t expected;
};

int main(void)
{
    static const struct test_case cases[] = {
        CASE("observed zero", FRAME "0", 1, 0),
        CASE("current bit", FRAME "1", 1, 1),
        CASE("history bit", FRAME "10000", 1, 0x10000),
        CASE("mixed bits", FRAME "50005", 1, 0x50005),
        CASE("leading zeroes", FRAME "00000000", 1, 0),
        CASE("upper hex", FRAME "ABCD1234", 1, 0xabcd1234),
        CASE("uint32 max", FRAME "ffffffff", 1, UINT32_MAX),
        CASE("unknown high bit preserved", FRAME "80000000", 1, 0x80000000),
        CASE("status nonzero low", "\1\0\0\0" "throttled=0x0", 0, 0),
        CASE("status nonzero high", "\0\0\0\1" "throttled=0x0", 0, 0),
        CASE("empty payload", "\0\0\0\0", 0, 0),
        CASE("wrong prefix", "\0\0\0\0" "throttled:0x0", 0, 0),
        CASE("empty digits", FRAME, 0, 0),
        CASE("overflow", FRAME "100000000", 0, 0),
        CASE("nine zero digits", FRAME "000000000", 0, 0),
        CASE("invalid hex", FRAME "g", 0, 0),
        CASE("negative", FRAME "-1", 0, 0),
        CASE("space", FRAME " 1", 0, 0),
        CASE("newline", FRAME "1\n", 0, 0),
        CASE("embedded nul", FRAME "1\0" "2", 0, 0),
        CASE("extra nul", FRAME "1\0", 0, 0),
        CASE("trailing junk", FRAME "1;X", 0, 0),
        {"missing NUL", (const unsigned char *)(FRAME "0"), sizeof(FRAME "0") - 1, 0, 0},
        {"short frame", (const unsigned char *)(FRAME "0"), 3, 0, 0},
        {"null input", NULL, 18, 0, 0},
    };
    const uint32_t sentinel = 0xa5a5a5a5;
    for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
        const struct test_case *t = &cases[i];
        uint32_t value = sentinel;
        int rc = gcmd_parse_throttled(t->buf, t->len, &value);
        if ((rc == 0) != t->ok ||
            value != (t->ok ? t->expected : sentinel)) {
            fprintf(stderr, "FAIL: %s rc=%d value=0x%08" PRIx32 "\n",
                    t->name, rc, value);
            return 1;
        }
        printf("[PASS] %s\n", t->name);
    }
    if (gcmd_parse_throttled((const unsigned char *)(FRAME "0"),
                             sizeof(FRAME "0"), NULL) == 0)
        return 1;
    puts("[PASS] null output");
    puts("[PASS] 26 parser cases");
    return 0;
}
