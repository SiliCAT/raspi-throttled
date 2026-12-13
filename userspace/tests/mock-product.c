/* SPDX-License-Identifier: GPL-2.0-only */
/* Keep the frozen B06 protocol mock. Move its test-only close marker to
   stderr so product stdout can be compared byte-for-byte. */
#define _POSIX_C_SOURCE 200809L
#include <stdio.h>

static int mock_note(const char *s)
{
    return fprintf(stderr, "%s\n", s);
}
#define puts mock_note
#include "../../experiments/vchiq/tests/mock-minimal-vchiq.c"
#undef puts
