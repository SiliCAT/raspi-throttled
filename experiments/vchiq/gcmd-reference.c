/* SPDX-License-Identifier: GPL-2.0-only */
/* D03.A04: optional GCMD service lifecycle; no firmware command. */
#define _POSIX_C_SOURCE 200809L
#include "vchiq_abi.h"
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <pthread.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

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
}

struct service_context {
    int fd;
    uint32_t handle;
    unsigned int closed;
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
        } else {
            /* A04 sends no message and expects no data/bulk events. */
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

static int service_lifecycle(int fd, const struct vq_config *cfg)
{
    struct service_context ctx = {.fd = fd, .handle = VQ_INVALID_HANDLE};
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
    return 0;
}

static int probe(int connect_mode)
{
    struct vq_config cfg = {0};
    struct vq_get_config args = {
        .config_size = sizeof(cfg),
        .pconfig = &cfg,
    };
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
        if (connect_mode == 2) {
            rc = service_lifecycle(fd, &cfg);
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
    if (rc == 0 && (puts(connect_mode == 2 ? "[PASS] GCMD service lifecycle and close" :
                          connect_mode ? "[PASS] CONNECT lifecycle and close" :
                          "[PASS] GET_CONFIG and close") == EOF ||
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
    if (argc == 2 && strcmp(argv[1], "--help") == 0) {
        puts("Usage: gcmd-reference --abi | --probe | --connect | --service | --help");
        puts("--abi: offline ABI report; --probe: GET_CONFIG only");
        puts("--connect: LIB_VERSION, CONNECT, SHUTDOWN and close; no GCMD");
        puts("--service: open and close GCMD; no firmware command");
        return 0;
    }
    fputs("Usage: gcmd-reference --abi | --probe | --connect | --service | --help\n", stderr);
    return 2;
}
