/* SPDX-License-Identifier: GPL-2.0-only */
/* D03.B03: single-thread legacy client lifecycle, no firmware command. */
#define _POSIX_C_SOURCE 200809L
#include "vchiq_abi.h"
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

#define CLIENT_VERSION 6U
#define MAX_EVENTS 8U
#define MESSAGE_CAPACITY 4088U

static void print_abi(void)
{
    puts("architecture=aarch64");
    printf("pointer_size=%zu\n", sizeof(void *));
    printf("client_lib_version=%u\n", CLIENT_VERSION);
    printf("config_size=%zu\n", sizeof(struct vq_config));
    printf("get_config_size=%zu\n", sizeof(struct vq_get_config));
    printf("service_params_size=%zu\n", sizeof(struct vq_service_params));
    printf("create_service_size=%zu\n", sizeof(struct vq_create_service));
    printf("completion_size=%zu\n", sizeof(struct vq_completion));
    printf("await_completion_size=%zu\n", sizeof(struct vq_await_completion));
    printf("get_config_ioctl=0x%08lx\n", (unsigned long)VQ_GET_CONFIG);
    printf("create_service_ioctl=0x%08lx\n", (unsigned long)VQ_CREATE_SERVICE);
    printf("await_completion_ioctl=0x%08lx\n", (unsigned long)VQ_AWAIT_COMPLETION);
    printf("close_service_ioctl=0x%08lx\n", (unsigned long)VQ_CLOSE_SERVICE);
}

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
    unsigned int opened = 0, closed = 0;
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
            printf("completion_events=%u opened=%u closed=%u\n",
                   count, opened, closed);
            puts("[PASS] completion queue drained (AWAIT_COMPLETION=0)");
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
            puts("[INFO] OPENED event");
        } else if (event.reason == VQ_SERVICE_CLOSED && !closed) {
            closed++;
            puts("[PASS] CLOSED event consumed (legacy reference release)");
        } else {
            fprintf(stderr, "FAIL: unexpected or duplicate event reason=%d\n",
                    event.reason);
            return 1;
        }
        fflush(stdout);
    }
    return 1;
}

static int service_lifecycle(int fd)
{
    unsigned char cookie = 0;
    struct vq_create_service args = {
        .params = {.fourcc = VQ_GCMD, .userdata = &cookie,
                   .version = 1, .version_min = 1},
        .is_open = 1, .is_vchi = 1, .handle = VQ_INVALID_HANDLE,
    };
    puts("[INFO] CREATE_SERVICE GCMD");
    fflush(stdout);
    int n = ioctl(fd, VQ_CREATE_SERVICE, &args);
    if (n < 0) {
        perror("VCHIQ CREATE_SERVICE GCMD");
        return 1;
    }
    if (n != 0 || args.handle == VQ_INVALID_HANDLE) {
        fputs("FAIL: invalid CREATE_SERVICE result\n", stderr);
        return 1;
    }
    printf("[PASS] CREATE_SERVICE GCMD handle=0x%08x\n", args.handle);
    puts("[INFO] CLOSE_SERVICE (single thread)");
    fflush(stdout);
    if (scalar_ioctl(fd, VQ_CLOSE_SERVICE, (unsigned long)args.handle,
                     "VCHIQ CLOSE_SERVICE"))
        return 1;
    puts("[PASS] CLOSE_SERVICE (legacy, no CLOSE_DELIVERED)");
    fflush(stdout);
    if (scalar_ioctl(fd, VQ_SHUTDOWN, 0UL, "VCHIQ SHUTDOWN"))
        return 1;
    puts("[PASS] SHUTDOWN");
    fflush(stdout);
    return drain_events(fd, &cookie);
}

static int probe(int mode)
{
    struct vq_config cfg = {0};
    struct vq_get_config args = {
        .config_size = sizeof(cfg), .pconfig = &cfg,
    };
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
        fputs("FAIL: invalid or incompatible B03 VCHIQ config\n", stderr);
        goto out;
    }
    printf("max_msg_size=%d\nbulk_threshold=%d\nmax_outstanding_bulks=%d\n"
           "max_services=%d\nversion=%d\nversion_min=%d\n",
           cfg.max_msg_size, cfg.bulk_threshold, cfg.max_outstanding_bulks,
           cfg.max_services, cfg.version, cfg.version_min);
    if (mode) {
        if (scalar_ioctl(fd, VQ_LIB_VERSION, CLIENT_VERSION,
                         "VCHIQ LIB_VERSION"))
            goto out;
        puts("[PASS] LIB_VERSION=6");
        fflush(stdout);
        if (scalar_ioctl(fd, VQ_CONNECT, 0UL, "VCHIQ CONNECT"))
            goto out;
        puts("[PASS] CONNECT");
        fflush(stdout);
        if (mode == 2) {
            rc = service_lifecycle(fd);
            goto out;
        }
        if (scalar_ioctl(fd, VQ_SHUTDOWN, 0UL, "VCHIQ SHUTDOWN"))
            goto out;
        puts("[PASS] SHUTDOWN");
    }
    rc = 0;
out:
    /* On close/shutdown failure, do not try a blind AWAIT or retry.
       File release is the kernel fallback, not a hard deadline guarantee. */
    if (close(fd) != 0) {
        perror("close /dev/vchiq");
        rc = 1;
    }
    if (rc == 0 &&
        (puts(mode == 2 ? "[PASS] single-thread GCMD lifecycle and close" :
              mode ? "[PASS] legacy CONNECT lifecycle and close" :
              "[PASS] GET_CONFIG and close") == EOF || fflush(stdout) == EOF))
        rc = 1;
    return rc;
}

int main(int argc, char **argv)
{
    static const char usage[] =
        "Usage: gcmd-minimal --abi | --probe | --connect | --service | --help";
    if (argc == 2 && !strcmp(argv[1], "--abi")) {
        print_abi();
        return fflush(stdout) == EOF;
    }
    if (argc == 2 && !strcmp(argv[1], "--probe"))
        return probe(0);
    if (argc == 2 && !strcmp(argv[1], "--connect"))
        return probe(1);
    if (argc == 2 && !strcmp(argv[1], "--service"))
        return probe(2);
    if (argc == 2 && !strcmp(argv[1], "--help")) {
        puts(usage);
        puts("B03: client version 6; single-thread; no firmware command");
        return fflush(stdout) == EOF;
    }
    fprintf(stderr, "%s\n", usage);
    return 2;
}
