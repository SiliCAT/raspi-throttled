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

/* A04: one VCHI-style GCMD client and modern close acknowledgement. */
#define VQ_GCMD 0x47434d44
#define VQ_INVALID_HANDLE UINT32_MAX
#define VQ_SERVICE_OPENED 0
#define VQ_SERVICE_CLOSED 1
#define VQ_MESSAGE_AVAILABLE 2

struct vq_service_params {
    int32_t fourcc;
    int (*callback)(int32_t, void *, uint32_t, void *);
    void *userdata;
    int16_t version;
    int16_t version_min;
};
struct vq_create_service {
    struct vq_service_params params;
    int32_t is_open;
    int32_t is_vchi;
    uint32_t handle;
};
struct vq_completion {
    int32_t reason;
    void *header;
    void *service_userdata;
    void *bulk_userdata;
};
struct vq_await_completion {
    uint32_t count;
    struct vq_completion *buf;
    uint32_t msgbufsize;
    uint32_t msgbufcount;
    void **msgbufs;
};

#define VQ_CREATE_SERVICE _IOWR(VQ_MAGIC, 2, struct vq_create_service)
#define VQ_AWAIT_COMPLETION _IOWR(VQ_MAGIC, 7, struct vq_await_completion)
#define VQ_CLOSE_SERVICE _IO(VQ_MAGIC, 11)
#define VQ_CLOSE_DELIVERED _IO(VQ_MAGIC, 17)

_Static_assert(sizeof(struct vq_service_params) == 32, "service params size");
_Static_assert(offsetof(struct vq_service_params, callback) == 8, "callback offset");
_Static_assert(offsetof(struct vq_service_params, userdata) == 16, "userdata offset");
_Static_assert(offsetof(struct vq_service_params, version) == 24, "service version offset");
_Static_assert(offsetof(struct vq_service_params, version_min) == 26, "service min offset");
_Static_assert(sizeof(struct vq_create_service) == 48, "create size");
_Static_assert(offsetof(struct vq_create_service, is_open) == 32, "open offset");
_Static_assert(offsetof(struct vq_create_service, is_vchi) == 36, "vchi offset");
_Static_assert(offsetof(struct vq_create_service, handle) == 40, "handle offset");
_Static_assert(sizeof(struct vq_completion) == 32, "completion size");
_Static_assert(offsetof(struct vq_completion, header) == 8, "header offset");
_Static_assert(offsetof(struct vq_completion, service_userdata) == 16, "completion userdata offset");
_Static_assert(offsetof(struct vq_completion, bulk_userdata) == 24, "bulk userdata offset");
_Static_assert(sizeof(struct vq_await_completion) == 32, "await size");
_Static_assert(offsetof(struct vq_await_completion, buf) == 8, "await buf offset");
_Static_assert(offsetof(struct vq_await_completion, msgbufsize) == 16, "msgbufsize offset");
_Static_assert(offsetof(struct vq_await_completion, msgbufcount) == 20, "msgbufcount offset");
_Static_assert(offsetof(struct vq_await_completion, msgbufs) == 24, "msgbufs offset");
_Static_assert(VQ_CREATE_SERVICE == 0xc030c402UL, "CREATE_SERVICE ioctl");
_Static_assert(VQ_AWAIT_COMPLETION == 0xc020c407UL, "AWAIT_COMPLETION ioctl");
_Static_assert(VQ_CLOSE_SERVICE == 0xc40bUL, "CLOSE_SERVICE ioctl");
_Static_assert(VQ_CLOSE_DELIVERED == 0xc411UL, "CLOSE_DELIVERED ioctl");

/* A06: one message element and VCHI-mode blocking dequeue. */
struct vq_element {
    const void *data;
    uint32_t size;
};
struct vq_queue_message {
    uint32_t handle;
    uint32_t count;
    const struct vq_element *elements;
};
struct vq_dequeue_message {
    uint32_t handle;
    int32_t blocking;
    uint32_t bufsize;
    void *buf;
};
#define VQ_QUEUE_MESSAGE _IOW(VQ_MAGIC, 4, struct vq_queue_message)
#define VQ_DEQUEUE_MESSAGE _IOWR(VQ_MAGIC, 8, struct vq_dequeue_message)

_Static_assert(sizeof(struct vq_element) == 16, "element size");
_Static_assert(offsetof(struct vq_element, size) == 8, "element size offset");
_Static_assert(sizeof(struct vq_queue_message) == 16, "queue size");
_Static_assert(offsetof(struct vq_queue_message, elements) == 8, "elements offset");
_Static_assert(sizeof(struct vq_dequeue_message) == 24, "dequeue size");
_Static_assert(offsetof(struct vq_dequeue_message, blocking) == 4, "blocking offset");
_Static_assert(offsetof(struct vq_dequeue_message, bufsize) == 8, "bufsize offset");
_Static_assert(offsetof(struct vq_dequeue_message, buf) == 16, "dequeue buf offset");
_Static_assert(VQ_QUEUE_MESSAGE == 0x4010c404UL, "QUEUE_MESSAGE ioctl");
_Static_assert(VQ_DEQUEUE_MESSAGE == 0xc018c408UL, "DEQUEUE_MESSAGE ioctl");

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
