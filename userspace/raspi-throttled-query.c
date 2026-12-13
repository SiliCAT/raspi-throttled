/* SPDX-License-Identifier: GPL-2.0-only */
/* D05.01: product CLI derived from frozen D03.B05 (c93e693). */
#define _POSIX_C_SOURCE 200809L
#include "vchiq_abi.h"
#include "gcmd-response.h"
#include "gcmd-receive.h"
#include <inttypes.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include <time.h>

#define CLIENT_VERSION 6U
#define MAX_EVENTS 8U
#define MESSAGE_CAPACITY 4088U

static int scalar_ioctl(int fd, unsigned long request, unsigned long arg,
                        const char *name)
{
    int rc = ioctl(fd, request, arg);
    if (rc < 0) {
        perror(name);
        return 1;
    }
    if (rc != 0) {
        fprintf(stderr, "FAIL: %s unexpected return=%d\n", name, rc);
        return 1;
    }
    return 0;
}

/* Called only after successful CLOSE_SERVICE and SHUTDOWN on a fresh
   client-6 instance. SHUTDOWN makes an empty completion queue return 0.
   In compatibility mode, consuming CLOSED drops its extra service ref. */
static int drain_events(int fd, const void *cookie)
{
    unsigned int opened = 0, closed = 0, messages = 0;
    for (unsigned int count = 0; count <= MAX_EVENTS; count++) {
        struct vq_completion event = {0};
        unsigned char msgbuf[MESSAGE_CAPACITY + 8U];
        void *buffers[] = {msgbuf};
        struct vq_await_completion args = {
            .count = 1, .buf = &event,
            .msgbufsize = sizeof(msgbuf), .msgbufcount = 1,
            .msgbufs = buffers,
        };
        int n = ioctl(fd, VQ_AWAIT_COMPLETION, &args);
        if (n < 0) {
            perror("VCHIQ AWAIT_COMPLETION");
            return 1;
        }
        if (n == 0) {
            if (closed != 1) {
                fputs("FAIL: missing CLOSED event\n", stderr);
                return 1;
            }
            return 0;
        }
        if (n != 1 || count == MAX_EVENTS) {
            fputs("FAIL: invalid or excessive completion count\n", stderr);
            return 1;
        }
        if (event.service_userdata != cookie || event.header != NULL ||
            event.bulk_userdata != NULL || args.msgbufcount != 1) {
            fputs("FAIL: unexpected completion payload or cookie\n", stderr);
            return 1;
        }
        if (event.reason == VQ_SERVICE_OPENED && !opened && !closed) {
            opened++;
        } else if (event.reason == VQ_MESSAGE_AVAILABLE &&
                   !messages && !closed) {
            messages++;
        } else if (event.reason == VQ_SERVICE_CLOSED && !closed) {
            closed++;
        } else {
            fprintf(stderr, "FAIL: unexpected or duplicate event reason=%d\n",
                    event.reason);
            return 1;
        }
    }
    return 1;
}

struct receive_context {
    int fd;
    struct vq_dequeue_message *request;
};

static int receive_now(void *opaque, uint64_t *ms)
{
    (void)opaque;
    struct timespec ts;
    if (clock_gettime(CLOCK_MONOTONIC, &ts) != 0)
        return -errno;
    *ms = (uint64_t)ts.tv_sec * 1000U + (uint64_t)ts.tv_nsec / 1000000U;
    return 0;
}

static int receive_dequeue(void *opaque)
{
    struct receive_context *ctx = opaque;
    int n = ioctl(ctx->fd, VQ_DEQUEUE_MESSAGE, ctx->request);
    return n < 0 ? -errno : n;
}

static int receive_sleep(void *opaque, unsigned int ms)
{
    (void)opaque;
    struct timespec ts = {.tv_sec = ms / 1000U,
                          .tv_nsec = (long)(ms % 1000U) * 1000000L};
    return nanosleep(&ts, NULL) == 0 ? 0 : -errno;
}

static int query_throttled(int fd, uint32_t handle, uint32_t *value)
{
    static const char command[] = "get_throttled";
    _Static_assert(sizeof(command) == 14, "fixed request including NUL");
    const struct vq_element element = {
        .data = command, .size = sizeof(command),
    };
    struct vq_queue_message send = {
        .handle = handle, .count = 1, .elements = &element,
    };
    unsigned char response[4088] = {0};
    struct vq_dequeue_message receive = {
        .handle = handle, .blocking = 0,
        .bufsize = sizeof(response), .buf = response,
    };

    int send_rc = ioctl(fd, VQ_QUEUE_MESSAGE, &send);
    if (send_rc < 0) {
        perror("VCHIQ QUEUE_MESSAGE");
        return 1;
    }
    if (send_rc != 0) {
        fprintf(stderr, "FAIL: VCHIQ QUEUE_MESSAGE unexpected return=%d\n", send_rc);
        return 1;
    }
    struct receive_context ctx = {.fd = fd, .request = &receive};
    const struct gcmd_receive_ops ops = {
        receive_now, receive_dequeue, receive_sleep
    };
    int n = gcmd_receive(&ops, &ctx);
    if (n < 0) {
        errno = -n;
        perror("VCHIQ DEQUEUE_MESSAGE");
        return 1;
    }
    if (n < 4 || (size_t)n > sizeof(response)) {
        fprintf(stderr, "FAIL: invalid response length=%d\n", n);
        return 1;
    }
    if (gcmd_parse_throttled(response, (size_t)n, value) != 0) {
        fputs("FAIL: invalid GCMD throttled response\n", stderr);
        return 1;
    }
    return 0;
}

static int service_lifecycle(int fd, uint32_t *value)
{
    unsigned char cookie = 0;
    struct vq_create_service args = {
        .params = {.fourcc = VQ_GCMD, .userdata = &cookie,
                   .version = 1, .version_min = 1},
        .is_open = 1, .is_vchi = 1, .handle = VQ_INVALID_HANDLE,
    };
    int n = ioctl(fd, VQ_CREATE_SERVICE, &args);
    if (n < 0) {
        perror("VCHIQ CREATE_SERVICE GCMD");
        return 1;
    }
    if (n != 0 || args.handle == VQ_INVALID_HANDLE) {
        fputs("FAIL: invalid CREATE_SERVICE result\n", stderr);
        return 1;
    }
    int query_rc = query_throttled(fd, args.handle, value);
    if (scalar_ioctl(fd, VQ_CLOSE_SERVICE, (unsigned long)args.handle,
                     "VCHIQ CLOSE_SERVICE"))
        return 1;
    if (scalar_ioctl(fd, VQ_SHUTDOWN, 0UL, "VCHIQ SHUTDOWN"))
        return 1;
    int drain_rc = drain_events(fd, &cookie);
    return query_rc || drain_rc;
}

static int query(void)
{
    struct vq_config cfg = {0};
    struct vq_get_config args = {
        .config_size = sizeof(cfg), .pconfig = &cfg,
    };
    uint32_t value = 0;
    int rc = 1;
    int fd = open("/dev/vchiq", O_RDWR | O_CLOEXEC);
    if (fd < 0) {
        perror("open /dev/vchiq");
        return 1;
    }
    int n = ioctl(fd, VQ_GET_CONFIG, &args);
    if (n < 0) {
        perror("VCHIQ GET_CONFIG");
        goto out;
    }
    if (n != 0 || cfg.version_min <= 0 || cfg.version_min > cfg.version ||
        cfg.version < 7 || cfg.version_min > (int)CLIENT_VERSION ||
        cfg.max_msg_size != (int)MESSAGE_CAPACITY ||
        cfg.bulk_threshold <= 0 || cfg.bulk_threshold > cfg.max_msg_size ||
        cfg.max_outstanding_bulks <= 0 || cfg.max_services <= 0) {
        fputs("FAIL: invalid or incompatible VCHIQ config\n", stderr);
        goto out;
    }
    if (scalar_ioctl(fd, VQ_LIB_VERSION, CLIENT_VERSION,
                     "VCHIQ LIB_VERSION"))
        goto out;
    if (scalar_ioctl(fd, VQ_CONNECT, 0UL, "VCHIQ CONNECT"))
        goto out;
    rc = service_lifecycle(fd, &value);
out:
    /* No retries or blind drain after CLOSE/SHUTDOWN failure. File release
       is a fallback, not a guarantee of a bounded kernel wait. */
    if (close(fd) != 0) {
        perror("close /dev/vchiq");
        rc = 1;
    }
    if (rc != 0)
        return 1;
    /* Publish only after successful query, explicit drain and fd close.
       Consumers must also check exit status, including stdout I/O errors. */
    if (printf("0x%08" PRIx32 "\n", value) < 0 || fflush(stdout) == EOF) {
        perror("write stdout");
        return 1;
    }
    return 0;
}

int main(int argc, char **argv)
{
    static const char usage[] = "Usage: raspi-throttled-query [--help]";
    if (argc == 1)
        return query();
    if (argc == 2 && !strcmp(argv[1], "--help")) {
        if (puts(usage) == EOF || fflush(stdout) == EOF) {
            perror("write stdout");
            return 1;
        }
        return 0;
    }
    fprintf(stderr, "%s\n", usage);
    return 2;
}
