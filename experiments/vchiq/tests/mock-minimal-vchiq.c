/* SPDX-License-Identifier: GPL-2.0-only */
/* B06: sequential fake VCHIQ instance; never accesses a real device. */
#define _POSIX_C_SOURCE 200809L
#include "../vchiq_abi.h"
#include <errno.h>
#include <fcntl.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define FAKE_FD 99
#define HANDLE 0x1001U
static const char *scenario;
static void *cookie;
static unsigned int state, sent, received, event_index;
static int empty_seen;

static int is(const char *s)
{
    return scenario && !strcmp(scenario,s);
}
static void require(int ok)
{
    if (!ok) {
        fputs("FAIL: mock protocol violation\n",stderr);
        fflush(stderr);
        _Exit(90);
    }
}
static int err(int e)
{
    errno=e;
    return -1;
}
static int inject(int e)
{
    fprintf(stderr,"[MOCK] injected %s\n",scenario);
    fflush(stderr);
    return err(e);
}
int __wrap_open(const char *path,int flags,...)
{
    scenario=getenv("GCMD_TEST_CASE");
    require(scenario && !state && !strcmp(path,"/dev/vchiq") &&
            flags==(O_RDWR|O_CLOEXEC));
    if (is("open"))
        return inject(EACCES);
    state=1;
    return FAKE_FD;
}
int __wrap_close(int fd)
{
    require(fd==FAKE_FD && state>=1);
    if (is("fd_close")) {
        require(state==7 && empty_seen);
        return inject(EIO);
    }
    if (state==7 && empty_seen)
        puts("[MOCK] explicit drain and fd close");
    return 0;
}
int __wrap_ioctl(int fd,unsigned long request,...)
{
    require(fd==FAKE_FD && state>=1);
    va_list ap;
    va_start(ap,request);
    int rc=0;
    switch(request) {
    case VQ_GET_CONFIG: {
        struct vq_get_config *a=va_arg(ap,struct vq_get_config *);
        require(state==1 && a->config_size==sizeof(*a->pconfig) && a->pconfig);
        if (is("config")) { rc=inject(EIO); break; }
        *a->pconfig=(struct vq_config){4088,4088,4,4096,8,3};
        if (is("incompatible"))
            a->pconfig->version_min=7;
        state=2;
        break;
    }
    case VQ_LIB_VERSION:
        require(state==2 && va_arg(ap,unsigned long)==6UL);
        if (is("version")) { rc=inject(EIO); break; }
        state=3;
        break;
    case VQ_CONNECT:
        require(state==3 && va_arg(ap,unsigned long)==0);
        if (is("connect")) { rc=inject(EIO); break; }
        state=4;
        break;
    case VQ_CREATE_SERVICE: {
        struct vq_create_service *a=va_arg(ap,struct vq_create_service *);
        require(state==4 && a->params.fourcc==VQ_GCMD &&
                a->params.version==1 && a->params.version_min==1 &&
                a->is_open==1 && a->is_vchi==1 && a->params.userdata &&
                !a->params.callback);
        if (is("create")) { rc=inject(EIO); break; }
        cookie=a->params.userdata;
        a->handle=HANDLE;
        state=5;
        break;
    }
    case VQ_QUEUE_MESSAGE: {
        struct vq_queue_message *a=va_arg(ap,struct vq_queue_message *);
        require(state==5 && !sent && a->handle==HANDLE && a->count==1 &&
                a->elements && a->elements[0].size==14 &&
                !memcmp(a->elements[0].data,"get_throttled",14));
        sent=1;
        if (is("queue")) rc=inject(EIO);
        break;
    }
    case VQ_DEQUEUE_MESSAGE: {
        struct vq_dequeue_message *a=va_arg(ap,struct vq_dequeue_message *);
        static const unsigned char zero[]="\0\0\0\0" "throttled=0x0";
        static const unsigned char nonzero[]="\0\0\0\0" "throttled=0x50005";
        static const unsigned char bad[]="\0\0\0\0" "throttled=0xg";
        const unsigned char *data=zero;
        size_t n=sizeof(zero);
        require(state==5 && sent && !received && a->handle==HANDLE &&
                !a->blocking && a->buf && a->bufsize==4088);
        if (is("dequeue")) { rc=inject(EIO); break; }
        if (is("timeout")) { rc=err(EAGAIN); break; }
        if (is("nonzero")) { data=nonzero; n=sizeof(nonzero); }
        if (is("parse")) { data=bad; n=sizeof(bad); }
        memcpy(a->buf,data,n);
        received=1;
        rc=(int)n;
        break;
    }
    case VQ_CLOSE_SERVICE:
        require(state==5 && va_arg(ap,unsigned long)==HANDLE);
        if (is("close_service")) { rc=inject(EIO); break; }
        state=6;
        break;
    case VQ_SHUTDOWN:
        require((state==4 || state==6) && va_arg(ap,unsigned long)==0);
        if (is("shutdown")) { rc=inject(EIO); break; }
        state=7;
        break;
    case VQ_AWAIT_COMPLETION: {
        struct vq_await_completion *a=va_arg(ap,struct vq_await_completion *);
        require(state==7 && !empty_seen && a->count==1 && a->buf &&
                a->msgbufsize==4096 && a->msgbufcount==1 &&
                a->msgbufs && a->msgbufs[0]);
        if (is("await")) { rc=inject(EIO); break; }
        if (is("bad_count")) { rc=2; break; }
        unsigned int i=event_index++;
        int reasons[4];
        unsigned int count=0;
        if (is("opened")) reasons[count++]=VQ_SERVICE_OPENED;
        if (received && !is("no_message")) reasons[count++]=VQ_MESSAGE_AVAILABLE;
        if (is("service_message")) reasons[count++]=VQ_MESSAGE_AVAILABLE;
        if (is("duplicate_message")) reasons[count++]=VQ_MESSAGE_AVAILABLE;
        if (!is("missing_closed")) reasons[count++]=VQ_SERVICE_CLOSED;
        if (is("duplicate_closed")) reasons[count++]=VQ_SERVICE_CLOSED;
        if (is("after_closed")) reasons[count++]=VQ_MESSAGE_AVAILABLE;
        if (i>=count) { empty_seen=1; break; }
        *a->buf=(struct vq_completion){.reason=reasons[i],.service_userdata=cookie};
        if (is("wrong_cookie")) a->buf->service_userdata=NULL;
        if (is("header")) a->buf->header=a->msgbufs[0];
        if (is("bulk")) a->buf->bulk_userdata=cookie;
        if (is("unknown")) a->buf->reason=99;
        if (is("buffer_count")) a->msgbufcount=0;
        rc=1;
        break;
    }
    default:
        /* Includes forbidden CLOSE_DELIVERED and arbitrary commands. */
        require(0);
    }
    va_end(ap);
    return rc;
}
