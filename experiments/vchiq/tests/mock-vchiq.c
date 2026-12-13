/* SPDX-License-Identifier: GPL-2.0-only */
/* A09: test-only fake device. Linker wrappers never open /dev/vchiq. */
#define _POSIX_C_SOURCE 200809L
#include "../vchiq_abi.h"
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define FAKE_FD 99
#define HANDLE 0x1001U
static const char *scenario;
static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t cv = PTHREAD_COND_INITIALIZER;
static void *cookie;
static int sent, notified, closing, delivered, ack, worker_error, shutdown_done;
static int received;

static int is(const char *s)
{
    return scenario && strcmp(scenario, s) == 0;
}
static int err(int e)
{
    errno = e;
    return -1;
}
int __wrap_open(const char *path, int flags, ...)
{
    scenario = getenv("GCMD_TEST_CASE");
    if (strcmp(path, "/dev/vchiq") || flags != (O_RDWR | O_CLOEXEC))
        return err(EINVAL);
    return is("open") ? err(EACCES) : FAKE_FD;
}
int __wrap_close(int fd)
{
    if (fd != FAKE_FD)
        return err(EBADF);
    return is("fd_close") ? err(EIO) : 0;
}

int __real_pthread_create(pthread_t *, const pthread_attr_t *,
                          void *(*)(void *), void *);
int __wrap_pthread_create(pthread_t *t, const pthread_attr_t *a,
                          void *(*fn)(void *), void *p)
{
    return is("thread_create") ? EAGAIN : __real_pthread_create(t,a,fn,p);
}
int __real_pthread_join(pthread_t, void **);
int __wrap_pthread_join(pthread_t t, void **p)
{
    int rc = __real_pthread_join(t,p);
    return rc ? rc : is("thread_join") ? EINVAL : 0;
}
int __wrap_ioctl(int fd, unsigned long request, ...)
{
    if (fd != FAKE_FD)
        return err(EBADF);
    va_list ap;
    va_start(ap, request);
    int rc = 0, failure = 0;
    pthread_mutex_lock(&lock);
    switch (request) {
    case VQ_GET_CONFIG: {
        struct vq_get_config *a = va_arg(ap, struct vq_get_config *);
        if (is("config") || a->config_size != sizeof(*a->pconfig)) {
            failure = EIO;
            break;
        }
        *a->pconfig = (struct vq_config){4088,4088,4,4096,8,3};
        break;
    }
    case VQ_LIB_VERSION:
        if (va_arg(ap, unsigned long) != VQ_VERSION || is("version"))
            failure = EIO;
        break;
    case VQ_CONNECT:
        if (va_arg(ap, unsigned long) != 0 || is("connect"))
            failure = EIO;
        break;
    case VQ_CREATE_SERVICE: {
        struct vq_create_service *a = va_arg(ap, struct vq_create_service *);
        if (is("create") || a->params.fourcc != VQ_GCMD ||
            a->params.version != 1 || a->params.version_min != 1 ||
            !a->is_open || !a->is_vchi || !a->params.userdata) {
            failure = EIO;
            break;
        }
        cookie = a->params.userdata;
        a->handle = HANDLE;
        break;
    }
    case VQ_QUEUE_MESSAGE: {
        struct vq_queue_message *a = va_arg(ap, struct vq_queue_message *);
        if (is("queue") || sent || a->handle != HANDLE || a->count != 1 ||
            a->elements[0].size != 14 ||
            memcmp(a->elements[0].data,"get_throttled",14)) {
            failure = EIO;
            break;
        }
        sent = 1;
        pthread_cond_broadcast(&cv);
        break;
    }
    case VQ_DEQUEUE_MESSAGE: {
        struct vq_dequeue_message *a = va_arg(ap, struct vq_dequeue_message *);
        static const unsigned char zero[] = "\0\0\0\0" "throttled=0x0";
        static const unsigned char nonzero[] = "\0\0\0\0" "throttled=0x50005";
        static const unsigned char malformed[] = "\0\0\0\0" "throttled=0xg";
        const unsigned char *data = zero;
        size_t n = sizeof(zero);
        if (!sent || received || a->handle != HANDLE || a->blocking != 0) {
            failure = EINVAL;
            break;
        }
        if (is("dequeue")) { failure = EIO; break; }
        if (is("timeout")) { failure = EAGAIN; break; }
        if (is("nonzero")) { data=nonzero; n=sizeof(nonzero); }
        if (is("parse")) { data=malformed; n=sizeof(malformed); }
        if (a->bufsize < n) { failure=EMSGSIZE; break; }
        memcpy(a->buf,data,n);
        received=1;
        rc=(int)n;
        break;
    }
    case VQ_AWAIT_COMPLETION: {
        struct vq_await_completion *a = va_arg(ap, struct vq_await_completion *);
        while (!shutdown_done && !(closing && !delivered) &&
               !(sent && !notified))
            pthread_cond_wait(&cv,&lock);
        if (shutdown_done)
            break;
        if (closing && is("await")) {
            /* Record the injected fault before waking the fatal-exit thread. */
            fputs("[MOCK] injected AWAIT_COMPLETION EIO\n", stderr);
            fflush(stderr);
            worker_error=1;
            failure=EIO;
            pthread_cond_broadcast(&cv);
            break;
        }
        if (a->count != 1 || !a->buf) {
            worker_error=1;
            failure=EINVAL;
            pthread_cond_broadcast(&cv);
            break;
        }
        *a->buf = (struct vq_completion){.service_userdata=cookie};
        if (sent && !notified) {
            a->buf->reason=VQ_MESSAGE_AVAILABLE;
            notified=1;
        } else {
            a->buf->reason=VQ_SERVICE_CLOSED;
            delivered=1;
        }
        rc=1;
        break;
    }
    case VQ_CLOSE_SERVICE:
        if (va_arg(ap,unsigned long)!=HANDLE || is("close_service")) {
            failure=EIO;
            break;
        }
        closing=1;
        pthread_cond_broadcast(&cv);
        while (!ack && !worker_error)
            pthread_cond_wait(&cv,&lock);
        if (worker_error)
            failure=EIO;
        break;
    case VQ_CLOSE_DELIVERED:
        if (va_arg(ap,unsigned long)!=HANDLE || !delivered || is("ack")) {
            if (is("ack") && delivered) {
                fputs("[MOCK] injected CLOSE_DELIVERED EIO\n", stderr);
                fflush(stderr);
            }
            failure=EIO;
            worker_error=1;
        } else {
            ack=1;
        }
        pthread_cond_broadcast(&cv);
        break;
    case VQ_SHUTDOWN:
        if (va_arg(ap,unsigned long)!=0 || is("shutdown")) {
            failure=EIO;
            break;
        }
        shutdown_done=1;
        pthread_cond_broadcast(&cv);
        break;
    default:
        failure=ENOTTY;
        break;
    }
    pthread_mutex_unlock(&lock);
    va_end(ap);
    return failure ? err(failure) : rc;
}
