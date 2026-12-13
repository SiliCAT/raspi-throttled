/* SPDX-License-Identifier: GPL-2.0-only */
/* D03.A01-A02 only: no CONNECT, no service, no firmware command. */
#define _POSIX_C_SOURCE 200809L
#include "vchiq_abi.h"
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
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
}

static int probe(void)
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
    rc = 0;
out:
    if (close(fd) != 0) {
        perror("close /dev/vchiq");
        rc = 1;
    }
    if (rc == 0 && (puts("[PASS] GET_CONFIG and close") == EOF ||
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
        return probe();
    if (argc == 2 && strcmp(argv[1], "--help") == 0) {
        puts("Usage: gcmd-reference --abi | --probe | --help");
        puts("--abi: offline ABI report; --probe: GET_CONFIG only");
        return 0;
    }
    fputs("Usage: gcmd-reference --abi | --probe | --help\n", stderr);
    return 2;
}
