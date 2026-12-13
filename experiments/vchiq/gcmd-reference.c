/* SPDX-License-Identifier: GPL-2.0-only */
/* D03.A08: bounded nonblocking receive after a single fixed GCMD query. */
#define _POSIX_C_SOURCE 200809L
#include "vchiq_abi.h"
#include "gcmd-response.h"
#include "gcmd-receive.h"
#include <errno.h>
#include <inttypes.h>
#include <fcntl.h>
#include <stdio.h>
#include <pthread.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <time.h>

static void print_abi(void)
{
    printf("architecture=aarch64\n");
    printf("pointer_size=%zu\n", sizeof(void *));
    printf("config_size=%zu\n", sizeof(struct vq_config));
    printf("get_config_size=%zu\n", sizeof(struct vq_get_config));
    printf("pconfig_offset=%zu\n", offsetof(struct vq_get_config, pconfig));
    printf("get_config_ioctl=0x%08lx\n", (unsigned long)VQ_GET_CONFIG);
    printf("service_params_size=%zu\n", sizeof(struct vq_service_params));
    printf("create_service_size=%zu\n", sizeof(struct vq_create_service));
    printf("completion_size=%zu\n", sizeof(struct vq_completion));
    printf("await_completion_size=%zu\n", sizeof(struct vq_await_completion));
    printf("create_service_ioctl=0x%08lx\n", (unsigned long)VQ_CREATE_SERVICE);
    printf("await_completion_ioctl=0x%08lx\n", (unsigned long)VQ_AWAIT_COMPLETION);
    printf("close_service_ioctl=0x%08lx\n", (unsigned long)VQ_CLOSE_SERVICE);
    printf("close_delivered_ioctl=0x%08lx\n", (unsigned long)VQ_CLOSE_DELIVERED);
    printf("element_size=%zu\n", sizeof(struct vq_element));
    printf("queue_message_size=%zu\n", sizeof(struct vq_queue_message));
    printf("dequeue_message_size=%zu\n", sizeof(struct vq_dequeue_message));
    printf("queue_message_ioctl=0x%08lx\n", (unsigned long)VQ_QUEUE_MESSAGE);
    printf("dequeue_message_ioctl=0x%08lx\n", (unsigned long)VQ_DEQUEUE_MESSAGE);
}

struct service_context {
    int fd;
    uint32_t handle;
    unsigned int closed;
    unsigned int message_events;
    int query_mode;
    int failed;
};

/* Only the worker updates closed/failed; main reads them after join. */
static void *completion_worker(void *opaque)
{
    struct service_context *ctx = opaque;
    for (;;) {
        struct vq_completion event = {0};
        unsigned char msgbuf[4096];
        void *buffers[] = {msgbuf};
        struct vq_await_completion args = {
            .count = 1, .buf = &event,
            .msgbufsize = sizeof(msgbuf), .msgbufcount = 1,
            .msgbufs = buffers,
        };
        int n = ioctl(ctx->fd, VQ_AWAIT_COMPLETION, &args);
        if (n == 0)
            break; /* SHUTDOWN wakes the waiter. */
        if (n != 1) {
            if (n < 0)
                perror("VCHIQ AWAIT_COMPLETION");
            else
                fputs("FAIL: invalid completion count\n", stderr);
            ctx->failed = 1;
            break;
        }
        if (event.service_userdata != ctx) {
            fputs("FAIL: unknown completion userdata\n", stderr);
            ctx->failed = 1;
            break;
        }
        if (event.reason == VQ_SERVICE_CLOSED) {
            if (event.header != NULL || ctx->closed != 0)
                ctx->failed = 1;
            /* Ack the close even if the event was otherwise unexpected. */
            if (ioctl(ctx->fd, VQ_CLOSE_DELIVERED,
                      (unsigned long)ctx->handle) != 0) {
                perror("VCHIQ CLOSE_DELIVERED");
                ctx->failed = 1;
                break;
            }
            ctx->closed++;
            puts("[PASS] CLOSED event / CLOSE_DELIVERED");
            fflush(stdout);
        } else if (event.reason == VQ_SERVICE_OPENED && !event.header) {
            puts("[INFO] OPENED event");
            fflush(stdout);
        } else if (event.reason == VQ_MESSAGE_AVAILABLE && !event.header &&
                   ctx->query_mode && ctx->closed == 0) {
            /* VCHI stores payload in the kernel message queue. Main receives it.
               Notification may be suppressed if DEQUEUE is already waiting. */
            ctx->message_events++;
            if (ctx->message_events > 1)
                ctx->failed = 1;
            puts("[INFO] MESSAGE_AVAILABLE event");
            fflush(stdout);
        } else {
            /* No bulk event or unsolicited message in service-only mode. */
            fprintf(stderr, "FAIL: unexpected event reason=%d\n", event.reason);
            ctx->failed = 1;
        }
    }
    return NULL;
}

static void fatal_lifecycle(const char *stage, int error)
{
    fprintf(stderr, "FAIL: %s: %s; aborting instance\n", stage, strerror(error));
    fflush(stderr);
    fflush(stdout);
    /* Do not call SHUTDOWN or join against a potentially stuck active service.
       Process teardown releases the fd; external timeout remains necessary. */
    _Exit(1);
}

/* One fixed command. Keep the CREATE_SERVICE use reference until close.
   Preserve raw diagnostics; normalize only after validated teardown. */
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

    puts("[INFO] QUEUE_MESSAGE get_throttled (14 bytes)");
    fflush(stdout);
    if (ioctl(fd, VQ_QUEUE_MESSAGE, &send) != 0) {
        perror("VCHIQ QUEUE_MESSAGE");
        return 1;
    }
    puts("[PASS] QUEUE_MESSAGE");
    printf("[INFO] DEQUEUE_MESSAGE nonblocking deadline=%u ms\n",
           GCMD_RESPONSE_TIMEOUT_MS);
    fflush(stdout);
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
    puts("[PASS] DEQUEUE_MESSAGE");
    printf("response_length=%d\n", n);
    printf("response_hex=");
    for (int i = 0; i < n; i++)
        printf("%02x", (unsigned int)response[i]);
    putchar('\n');

    uint32_t status = (uint32_t)response[0] |
                      ((uint32_t)response[1] << 8) |
                      ((uint32_t)response[2] << 16) |
                      ((uint32_t)response[3] << 24);
    printf("firmware_status=%" PRIu32 "\n", status);
    /* Escape nonprintable bytes instead of passing firmware text to a terminal. */
    printf("response_text=");
    for (int i = 4; i < n; i++) {
        unsigned char ch = response[i];
        if (ch >= 0x20 && ch <= 0x7e && ch != '\\')
            putchar(ch);
        else
            printf("\\x%02x", (unsigned int)ch);
    }
    putchar('\n');
    fflush(stdout);
    if (gcmd_parse_throttled(response, (size_t)n, value) != 0) {
        fputs("FAIL: invalid GCMD throttled response\n", stderr);
        return 1;
    }
    puts("[PASS] GCMD response validated");
    return 0;
}

static int service_lifecycle(int fd, const struct vq_config *cfg, int query_mode,
                             uint32_t *value)
{
    struct service_context ctx = {.fd = fd, .handle = VQ_INVALID_HANDLE,
                                  .query_mode = query_mode};
    struct vq_create_service args = {
        .params = {.fourcc = VQ_GCMD, .userdata = &ctx,
                   .version = 1, .version_min = 1},
        .is_open = 1, .is_vchi = 1, .handle = VQ_INVALID_HANDLE,
    };
    pthread_t worker;

    /* A04 admits the reviewed 4096-byte slot layout only. */
    if (cfg->max_msg_size != 4088) {
        fputs("FAIL: unexpected A04 message capacity\n", stderr);
        return 1;
    }
    puts("[INFO] CREATE_SERVICE GCMD");
    fflush(stdout);
    if (ioctl(fd, VQ_CREATE_SERVICE, &args) != 0) {
        perror("VCHIQ CREATE_SERVICE GCMD");
        return 1;
    }
    if (args.handle == VQ_INVALID_HANDLE)
        fatal_lifecycle("invalid service handle", EPROTO);
    ctx.handle = args.handle;
    printf("[PASS] CREATE_SERVICE GCMD handle=0x%08x\n", ctx.handle);
    fflush(stdout);

    /* Client OPEN waits for firmware ACK in the kernel, not for the
       userspace completion worker. No commands are queued before this point.
       Start the worker before CLOSE; its handle is now immutable. */
    int err = pthread_create(&worker, NULL, completion_worker, &ctx);
    if (err != 0)
        fatal_lifecycle("pthread_create", err);
    int query_rc = query_mode ? query_throttled(fd, ctx.handle, value) : 0;
    puts("[INFO] CLOSE_SERVICE");
    fflush(stdout);
    if (ioctl(fd, VQ_CLOSE_SERVICE, (unsigned long)ctx.handle) != 0)
        fatal_lifecycle("CLOSE_SERVICE", errno);
    puts("[PASS] CLOSE_SERVICE");
    fflush(stdout);
    if (ioctl(fd, VQ_SHUTDOWN, 0UL) != 0)
        fatal_lifecycle("SHUTDOWN", errno);
    puts("[PASS] SHUTDOWN");
    fflush(stdout);
    err = pthread_join(worker, NULL);
    if (err != 0)
        fatal_lifecycle("pthread_join", err);
    if (ctx.failed || ctx.closed != 1) {
        fputs("FAIL: completion lifecycle not verified\n", stderr);
        return 1;
    }
    puts("[PASS] Completion thread joined");
    return query_rc;
}

static int probe(int connect_mode)
{
    struct vq_config cfg = {0};
    struct vq_get_config args = {
        .config_size = sizeof(cfg),
        .pconfig = &cfg,
    };
    uint32_t value = 0;
    int rc = 1;
    int fd = open("/dev/vchiq", O_RDWR | O_CLOEXEC);
    if (fd < 0) {
        perror("open /dev/vchiq");
        return 1;
    }

    if (ioctl(fd, VQ_GET_CONFIG, &args) != 0) {
        perror("VCHIQ GET_CONFIG");
        goto out;
    }
    if (cfg.version_min <= 0 || cfg.version_min > cfg.version ||
        cfg.version < VQ_VERSION_MIN || cfg.version_min > VQ_VERSION ||
        cfg.max_msg_size <= 0 || cfg.bulk_threshold <= 0 ||
        cfg.bulk_threshold > cfg.max_msg_size ||
        cfg.max_outstanding_bulks <= 0 || cfg.max_services <= 0) {
        fputs("FAIL: invalid or incompatible VCHIQ config\n", stderr);
        goto out;
    }

    printf("max_msg_size=%d\n", cfg.max_msg_size);
    printf("bulk_threshold=%d\n", cfg.bulk_threshold);
    printf("max_outstanding_bulks=%d\n", cfg.max_outstanding_bulks);
    printf("max_services=%d\n", cfg.max_services);
    printf("version=%d\n", cfg.version);
    printf("version_min=%d\n", cfg.version_min);
    if (connect_mode) {
        /* A03 admits the modern lifecycle only; no legacy fallback. */
        if (cfg.version < 7) {
            fputs("FAIL: modern library version negotiation unavailable\n", stderr);
            goto out;
        }
        if (ioctl(fd, VQ_LIB_VERSION, (unsigned long)VQ_VERSION) != 0) {
            perror("VCHIQ LIB_VERSION");
            goto out;
        }
        puts("[PASS] LIB_VERSION");
        fflush(stdout);
        if (ioctl(fd, VQ_CONNECT, 0UL) != 0) {
            perror("VCHIQ CONNECT");
            goto out;
        }
        puts("[PASS] CONNECT");
        fflush(stdout);
        if (connect_mode >= 2) {
            rc = service_lifecycle(fd, &cfg, connect_mode == 3, &value);
            goto out;
        }
        /* No services have been registered on this instance. */
        if (ioctl(fd, VQ_SHUTDOWN, 0UL) != 0) {
            perror("VCHIQ SHUTDOWN");
            goto out;
        }
        puts("[PASS] SHUTDOWN");
        fflush(stdout);
    }
    rc = 0;
out:
    if (close(fd) != 0) {
        perror("close /dev/vchiq");
        rc = 1;
    }
    if (rc == 0 && (puts(connect_mode == 3 ? "[PASS] GCMD query lifecycle and close" :
                          connect_mode == 2 ? "[PASS] GCMD service lifecycle and close" :
                          connect_mode ? "[PASS] CONNECT lifecycle and close" :
                          "[PASS] GET_CONFIG and close") == EOF ||
                    fflush(stdout) == EOF))
        rc = 1;
    /* A07: no normalized result until query, close ack, join and fd close pass. */
    if (rc == 0 && connect_mode == 3 &&
        (printf("throttled_value=0x%08" PRIx32 "\n", value) < 0 ||
         fflush(stdout) == EOF))
        rc = 1;
    return rc;
}

int main(int argc, char **argv)
{
    if (argc == 2 && strcmp(argv[1], "--abi") == 0) {
        print_abi();
        return fflush(stdout) == EOF;
    }
    if (argc == 2 && strcmp(argv[1], "--probe") == 0)
        return probe(0);
    if (argc == 2 && strcmp(argv[1], "--connect") == 0)
        return probe(1);
    if (argc == 2 && strcmp(argv[1], "--service") == 0)
        return probe(2);
    if (argc == 2 && strcmp(argv[1], "--query") == 0)
        return probe(3);
    if (argc == 2 && strcmp(argv[1], "--help") == 0) {
        puts("Usage: gcmd-reference --abi | --probe | --connect | --service | --query | --help");
        puts("--abi: offline ABI report; --probe: GET_CONFIG only");
        puts("--connect: LIB_VERSION, CONNECT, SHUTDOWN and close; no GCMD");
        puts("--service: open and close GCMD; no firmware command");
        puts("--query: one fixed get_throttled; strict response and normalized value");
        return 0;
    }
    fputs("Usage: gcmd-reference --abi | --probe | --connect | --service | --query | --help\n", stderr);
    return 2;
}
