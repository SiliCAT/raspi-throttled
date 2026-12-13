/* SPDX-License-Identifier: GPL-2.0-only */
/* D03.B05: single-thread legacy client with one fixed firmware query. */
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
    printf("element_size=%zu\n", sizeof(struct vq_element));
    printf("queue_message_size=%zu\n", sizeof(struct vq_queue_message));
    printf("dequeue_message_size=%zu\n", sizeof(struct vq_dequeue_message));
    printf("queue_message_ioctl=0x%08lx\n", (unsigned long)VQ_QUEUE_MESSAGE);
    printf("dequeue_message_ioctl=0x%08lx\n", (unsigned long)VQ_DEQUEUE_MESSAGE);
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
static int drain_events(int fd, const void *cookie, int query_mode)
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
            printf("completion_events=%u opened=%u closed=%u messages=%u\n",
                   count, opened, closed, messages);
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
        } else if (event.reason == VQ_MESSAGE_AVAILABLE && query_mode &&
                   !messages && !closed) {
            messages++;
            puts("[INFO] MESSAGE_AVAILABLE event");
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

static int service_lifecycle(int fd, int query_mode, uint32_t *value)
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
    int query_rc = query_mode ? query_throttled(fd, args.handle, value) : 0;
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
    int drain_rc = drain_events(fd, &cookie, query_mode);
    return query_rc || drain_rc;
}

static int probe(int mode)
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
        if (mode >= 2) {
            rc = service_lifecycle(fd, mode == 3, &value);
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
        (puts(mode == 3 ? "[PASS] single-thread GCMD query lifecycle and close" :
              mode == 2 ? "[PASS] single-thread GCMD lifecycle and close" :
              mode ? "[PASS] legacy CONNECT lifecycle and close" :
              "[PASS] GET_CONFIG and close") == EOF || fflush(stdout) == EOF))
        rc = 1;
    /* Never publish a normalized value before successful query and teardown. */
    if (rc == 0 && mode == 3 &&
        (printf("throttled_value=0x%08" PRIx32 "\n", value) < 0 ||
         fflush(stdout) == EOF))
        rc = 1;
    return rc;
}

int main(int argc, char **argv)
{
    static const char usage[] =
        "Usage: gcmd-minimal --abi | --probe | --connect | --service | --query | --help";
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
    if (argc == 2 && !strcmp(argv[1], "--query"))
        return probe(3);
    if (argc == 2 && !strcmp(argv[1], "--help")) {
        puts(usage);
        puts("B05: client version 6; single-thread; --query sends fixed get_throttled");
        return fflush(stdout) == EOF;
    }
    fprintf(stderr, "%s\n", usage);
    return 2;
}
