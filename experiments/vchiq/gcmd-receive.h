/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef GCMD_RECEIVE_H
#define GCMD_RECEIVE_H
#include <errno.h>
#include <stdint.h>

#define GCMD_RESPONSE_TIMEOUT_MS 2000U
#define GCMD_RESPONSE_POLL_MS 10U

/* Only empty-queue results may be retried; never retransmit the command.
   Ops return negative errno (dequeue may return a nonnegative byte count).
   The deadline bounds userspace polling, not time spent inside an ioctl. */
struct gcmd_receive_ops {
    int (*now)(void *, uint64_t *);
    int (*dequeue)(void *);
    int (*sleep_ms)(void *, unsigned int);
};
static inline int gcmd_receive(const struct gcmd_receive_ops *ops, void *ctx)
{
    uint64_t start, now;
    int rc = ops->now(ctx, &start);
    if (rc < 0)
        return rc;
    for (;;) {
        rc = ops->now(ctx, &now);
        if (rc < 0)
            return rc;
        if (now < start)
            return -EIO;
        if (now - start >= GCMD_RESPONSE_TIMEOUT_MS)
            return -ETIMEDOUT;
        int n = ops->dequeue(ctx);
        if (n < 0 && n != -EAGAIN && n != -EWOULDBLOCK)
            return n;
        rc = ops->now(ctx, &now);
        if (rc < 0)
            return rc;
        if (now < start)
            return -EIO;
        if (now - start >= GCMD_RESPONSE_TIMEOUT_MS)
            return -ETIMEDOUT;
        if (n >= 0)
            return n;
        uint64_t left = GCMD_RESPONSE_TIMEOUT_MS - (now - start);
        unsigned int pause = left < GCMD_RESPONSE_POLL_MS ?
            (unsigned int)left : GCMD_RESPONSE_POLL_MS;
        rc = ops->sleep_ms(ctx, pause);
        if (rc < 0)
            return rc;
    }
}
#endif
