/* SPDX-License-Identifier: GPL-2.0-only */
#include "../gcmd-receive.h"
#include <stdio.h>

struct fake {
    uint64_t now;
    unsigned int calls, sleeps, ready;
    int result, clock_error, sleep_error;
    unsigned int delay;
};
static int fake_now(void *p, uint64_t *out)
{
    struct fake *f = p;
    if (f->clock_error)
        return f->clock_error;
    *out = f->now;
    return 0;
}
static int fake_dequeue(void *p)
{
    struct fake *f = p;
    f->calls++;
    if (f->calls < f->ready)
        return -EAGAIN;
    f->now += f->delay;
    return f->result;
}
static int fake_sleep(void *p, unsigned int ms)
{
    struct fake *f = p;
    f->sleeps++;
    f->now += ms;
    return f->sleep_error;
}
int main(void)
{
    const struct gcmd_receive_ops ops = {fake_now, fake_dequeue, fake_sleep};
    struct {
        const char *name;
        struct fake input;
        int expected;
        unsigned int calls, sleeps;
    } cases[] = {
        {"immediate response", {.ready=1,.result=18}, 18,1,0},
        {"delayed response", {.ready=4,.result=18},18,4,3},
        {"empty queue deadline", {.ready=999,.result=18},-ETIMEDOUT,200,200},
        {"late response rejected", {.ready=1,.result=18,.delay=2000},-ETIMEDOUT,1,0},
        {"dequeue EIO", {.ready=1,.result=-EIO},-EIO,1,0},
        {"dequeue EINTR", {.ready=1,.result=-EINTR},-EINTR,1,0},
        {"dequeue ENOTCONN", {.ready=1,.result=-ENOTCONN},-ENOTCONN,1,0},
        {"sleep EINTR", {.ready=2,.result=18,.sleep_error=-EINTR},-EINTR,1,1},
        {"clock failure", {.clock_error=-EIO},-EIO,0,0},
        {"zero length passed to parser", {.ready=1,.result=0},0,1,0},
    };
    for (size_t i=0; i<sizeof(cases)/sizeof(cases[0]); i++) {
        struct fake *f=&cases[i].input;
        int rc=gcmd_receive(&ops,f);
        if (rc!=cases[i].expected || f->calls!=cases[i].calls ||
            f->sleeps!=cases[i].sleeps) {
            fprintf(stderr,"FAIL: %s rc=%d calls=%u sleeps=%u\n",
                    cases[i].name,rc,f->calls,f->sleeps);
            return 1;
        }
        printf("[PASS] %s\n",cases[i].name);
    }
    puts("[PASS] 10 receive deadline cases");
    return 0;
}
