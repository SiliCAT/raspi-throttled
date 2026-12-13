/* SPDX-License-Identifier: GPL-2.0-only */
/* Independent native AArch64 ABI declarations; see README.md for sources. */
#ifndef RASPI_VCHIQ_ABI_H
#define RASPI_VCHIQ_ABI_H

#include <stdint.h>
#include <stddef.h>
#include <sys/ioctl.h>

#if !defined(__aarch64__) || __BYTE_ORDER__ != __ORDER_LITTLE_ENDIAN__
#error "This experiment admits only native little-endian AArch64"
#endif

#define VQ_MAGIC 0xc4
#define VQ_VERSION 8
#define VQ_VERSION_MIN 3

struct vq_config {
    int32_t max_msg_size;
    int32_t bulk_threshold;
    int32_t max_outstanding_bulks;
    int32_t max_services;
    int16_t version;
    int16_t version_min;
};

struct vq_get_config {
    uint32_t config_size;
    struct vq_config *pconfig;
};

#define VQ_CONNECT _IO(VQ_MAGIC, 0)
#define VQ_SHUTDOWN _IO(VQ_MAGIC, 1)
#define VQ_LIB_VERSION _IO(VQ_MAGIC, 16)
#define VQ_GET_CONFIG _IOWR(VQ_MAGIC, 10, struct vq_get_config)

_Static_assert(sizeof(void *) == 8, "LP64 pointer size");
_Static_assert(sizeof(struct vq_config) == 20, "config size");
_Static_assert(offsetof(struct vq_config, version) == 16, "version offset");
_Static_assert(offsetof(struct vq_config, version_min) == 18, "min offset");
_Static_assert(sizeof(struct vq_get_config) == 16, "get_config size");
_Static_assert(offsetof(struct vq_get_config, pconfig) == 8, "pointer offset");
_Static_assert(VQ_CONNECT == 0xc400UL, "CONNECT ioctl");
_Static_assert(VQ_SHUTDOWN == 0xc401UL, "SHUTDOWN ioctl");
_Static_assert(VQ_LIB_VERSION == 0xc410UL, "LIB_VERSION ioctl");
_Static_assert(VQ_GET_CONFIG == 0xc010c40aUL, "GET_CONFIG ioctl");

#endif
