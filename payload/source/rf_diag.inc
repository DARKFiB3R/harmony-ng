/* Remote diagnostics. Only the RF thread receives data. API readers duplicate
 * the unlinked file once verified, so a slow browser never blocks RF. */
#include <fcntl.h>
#include <sys/socket.h>
#include <time.h>

enum phase { IDLE, WAITING, REQUESTED, RECEIVING, READY, FAILED };
struct capture {
    bool capable;
    enum phase state;
    uint64_t heard, changed, start;
    unsigned tries, limit, source;
    uint32_t id, size, got, crc, running_crc;
    uint8_t digest[20];
    FILE *file;
    sha256_ctx_t sha;
};
static struct capture captures[MAX_PAIRED_REMOTES];
static pthread_mutex_t capture_lock = PTHREAD_MUTEX_INITIALIZER;

static uint64_t diag_now(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC,&ts);
    return (uint64_t)ts.tv_sec*1000 + ts.tv_nsec/1000000;
}
static void discard(struct capture *d, enum phase state) {
    if (d->file) fclose(d->file);
    d->file = NULL;
    d->state = state;
}
void rf_diag_forget(uint8_t slot) {
    if (!slot || slot>MAX_PAIRED_REMOTES) return;
    pthread_mutex_lock(&capture_lock);
    struct capture *d = captures+slot-1;
    discard(d,IDLE);
    memset(d,0,sizeof(*d));
    pthread_mutex_unlock(&capture_lock);
}
void rf_diag_heard(uint8_t slot, int capability) {
    if (!slot || slot>MAX_PAIRED_REMOTES) return;
    pthread_mutex_lock(&capture_lock);
    struct capture *d = captures+slot-1;
    d->heard = diag_now();
    if (capability>=0) {
        d->capable = capability != 0;
        if (!d->capable) discard(d,IDLE);
    }
    pthread_mutex_unlock(&capture_lock);
}
static void control(int slot, struct capture *d, bool cancel) {
    uint8_t p[6] = {cancel ? 0 : d->limit/1024, d->source};
    for (int i=0;i<4;i++) p[2+i]=d->id>>(8*i);
    rf_frame_t f;
    rf_build_frame(&f,slot,RF_MSG_DIAG_CONTROL,++g_tx_seq,0,p,sizeof(p));
    rf_send_frame(&f);
}
void rf_diag_tick(bool busy) {
    pthread_mutex_lock(&capture_lock);
    uint64_t now = diag_now();
    for (int i=0;i<MAX_PAIRED_REMOTES;i++) {
        struct capture *d=captures+i;
        uint64_t elapsed = now-d->changed;
        if (d->state==READY && elapsed>300000) discard(d,IDLE);
        if ((d->state==RECEIVING && (elapsed>20000 || now-d->start>900000)) ||
            (d->state==REQUESTED && elapsed>15000) ||
            (d->state==WAITING && elapsed>3600000)) discard(d,FAILED);
        if (!busy && d->heard && now-d->heard<2000 && (d->state==WAITING ||
            (d->state==REQUESTED && elapsed>=3000 && d->tries<3))) {
            d->state=REQUESTED;
            d->tries++;
            d->changed=now;
            control(i+1,d,false);
        }
    }
    pthread_mutex_unlock(&capture_lock);
}

/* Sequential stop-and-wait. Repeat the ACK for a duplicate without appending. */
static int diag_rx(struct capture *d,uint8_t type,const uint8_t *p,bool ir) {
    if (type==RF_MSG_BLOB_START) {
        if (p[0]!=RF_BLOB_KIND_DIAG_LOG) return d->state==RECEIVING ? RF_BLOB_BUSY : -1;
        uint32_t n=get_le32(p+2);
        if (ir || p[1]!=RF_BLOB_FMT_RAW || !n || n>d->limit || get_le32(p+10)!=d->id) return RF_BLOB_BUSY;
        if (d->state==RECEIVING && !d->got && d->size==n && d->crc==get_le32(p+6)) return RF_BLOB_OK;
        if (d->state!=REQUESTED) return RF_BLOB_BUSY;
        char path[]="/tmp/hng-diag-XXXXXX";
        int fd=mkstemp(path);
        if (fd>=0) {
            if (unlink(path) != 0) { close(fd); discard(d,FAILED); return RF_BLOB_NO_SPACE; }
            fcntl(fd,F_SETFD,FD_CLOEXEC);
            d->file=fdopen(fd,"w+b");
            // cppcheck-suppress doubleFree ; fdopen() failed, so fd is still ours to close, once
            if (!d->file) close(fd);
        }
        if (!d->file) { discard(d,FAILED); return RF_BLOB_NO_SPACE; }
        sha256_init(&d->sha);
        d->size=n;
        d->running_crc=UINT32_MAX;
        d->crc=get_le32(p+6);
        d->changed=d->start=diag_now();
        d->state=RECEIVING;
        return RF_BLOB_OK;
    }
    if (ir) return -1;
    if (d->state==READY && type==RF_MSG_BLOB_END && p[0]==1 && !memcmp(d->digest,p+1,20)) return RF_BLOB_OK;
    if (d->state!=RECEIVING) return -1;
    if (type==RF_MSG_BLOB_CHUNK) {
        unsigned off=(p[0]+256u*p[1])*RF_BLOB_CHUNK_BYTES, n=p[2];
        if (!n || n>RF_BLOB_CHUNK_BYTES || off>d->got || off+n>d->size ||
            (n<RF_BLOB_CHUNK_BYTES && off+n!=d->size)) return RF_BLOB_BUSY;
        if (off==d->got) {
            if (fwrite(p+3,1,n,d->file)!=n) { discard(d,FAILED); return RF_BLOB_NO_SPACE; }
            sha256_update(&d->sha,p+3,n);
            for (unsigned i=0;i<n;i++) {
                d->running_crc ^= p[3+i];
                for (int bit=0;bit<8;bit++)
                    d->running_crc=(d->running_crc>>1) ^ (0xEDB88320u & (0u-(d->running_crc&1)));
            }
            d->got+=n;
            d->changed=diag_now();
        }
        return RF_BLOB_OK;
    }
    uint8_t hash[32];
    sha256_final(hash,&d->sha);
    if (p[0]!=1 || d->got!=d->size || ~d->running_crc!=d->crc || memcmp(hash,p+1,20) || fflush(d->file)) {
        discard(d,FAILED);
        return RF_BLOB_BAD_DIGEST;
    }
    memcpy(d->digest,hash,20);
    d->state=READY;
    d->changed=diag_now();
    return RF_BLOB_OK;
}
static bool diag_write(int fd,const void *bytes,size_t n) {
    const char *p=bytes;
    while (n) {
        ssize_t k=send(fd,p,n,MSG_NOSIGNAL);
        if (k<=0) return false;
        p+=k; n-=k;
    }
    return true;
}
void rf_diag_api(int cli,int slot,int op,unsigned src,unsigned kb) {
    static const char *states[]={"idle","waiting","requested","receiving","ready","failed"};
    static uint32_t serial;
    char response[512];
    int fd=-1;
    pthread_mutex_lock(&capture_lock);
    struct capture *d=slot>=1 && slot<=MAX_PAIRED_REMOTES ? captures+slot-1 : NULL;
    const char *error=NULL;
    if (!d) error="Select a paired slot";
    else if (op==1) {
        if (src>3 || !kb || kb>64) error="Invalid source or size";
        else if (!d->capable) error="Waiting for a compatible remote version report";
        else if (d->state>=WAITING && d->state<=RECEIVING) error="Capture already pending";
        else {
            discard(d,WAITING);
            if (!serial) serial=(uint32_t)diag_now();
            if (!++serial) ++serial;
            d->id=serial;
            d->changed=diag_now();
            d->got=d->tries=d->size=0;
            d->limit=kb*1024;
            d->source=src;
        }
    } else if (op==2) {
        if (d->state==REQUESTED || d->state==RECEIVING) control(slot,d,true);
        discard(d,IDLE);
    } else if (op==3) {
        if (d->state!=READY || (fd=fcntl(fileno(d->file),F_DUPFD_CLOEXEC,0))<0) error="No verified capture";
    }
    if (error) snprintf(response,sizeof(response),"HTTP/1.1 409 Conflict\r\nCache-Control: no-store\r\nContent-Type: application/json\r\nConnection: close\r\n\r\n{\"error\":\"%s\"}",error);
    else if (fd>=0) snprintf(response,sizeof(response),"HTTP/1.1 200 OK\r\nContent-Type: application/octet-stream\r\nContent-Disposition: attachment; filename=remote-%d.log\r\nCache-Control: no-store\r\nContent-Length: %u\r\nConnection: close\r\n\r\n",slot,d->size);
    else snprintf(response,sizeof(response),"HTTP/1.1 %s\r\nContent-Type: application/json\r\nCache-Control: no-store\r\nConnection: close\r\n\r\n{\"state\":\"%s\",\"capable\":%s,\"received\":%u,\"total\":%u}",op==1?"202 Accepted":"200 OK",states[d->state],d->capable?"true":"false",d->got,d->size);
    pthread_mutex_unlock(&capture_lock);
    bool ok=diag_write(cli,response,strlen(response));
    if (fd>=0) {
        char buf[1024];
        off_t pos=0;
        ssize_t n;
        while (ok && (n=pread(fd,buf,sizeof(buf),pos))>0) {
            ok=diag_write(cli,buf,n);
            pos+=n;
        }
        close(fd);
    }
}
