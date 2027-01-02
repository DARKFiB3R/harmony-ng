/* nbd_client: a network block device (NBD) for the Linux 6.18 Hub system, in the nbd kernel module
 * package (docs/KERNEL_PACKAGES.md).
 *
 *   nbd_client probe HOST PORT EXPORT                      the export's size and flags
 *   nbd_client connect HOST PORT EXPORT INDEX [SECONDS]    /dev/nbd<INDEX>; returns once it is there
 *   nbd_client disconnect INDEX                            takes it away (unmount it first)
 *
 * connect leaves a process behind that waits for the kernel's "link dead" message, connects again
 * and gives the kernel the new socket. The kernel holds the reads and writes meanwhile, SECONDS at
 * most (default 120), so the file system on the device does not see a short outage. After that they
 * fail. This needs the netlink interface: with the older ioctl one (BusyBox nbd-client) a lost
 * connection ends the device under the mounted file system.
 *
 * NBD has no login and no encryption here: only for a trusted network. */
#include <arpa/inet.h>
#include <errno.h>
#include <linux/genetlink.h>
#include <linux/nbd-netlink.h>
#include <linux/netlink.h>
#include <netdb.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <syslog.h>
#include <unistd.h>

#define IO_TIMEOUT 15    /* seconds without an answer until the kernel gives up a connection */
#define NET_TIMEOUT 5    /* seconds for each step of a connection attempt */
#define RETRY 2          /* seconds between two attempts */

#define FIXED_NEWSTYLE 1
#define NO_ZEROES 2
#define OPT_GO 7
#define REP_MAGIC 0x3e889045565a9ULL
#define REP_ACK 1
#define REP_INFO 3
#define REP_ERROR 0x80000000U
#define INFO_EXPORT 0
#define INFO_BLOCK_SIZE 3
#define FLAG_READ_ONLY 2
#define FLAG_FLUSH 4

struct export {
    uint64_t size;
    uint16_t flags;
    uint32_t block;
};

static int quiet;   /* the process left behind has no terminal: syslog */
#define say(...) do { if (quiet) syslog(LOG_WARNING, __VA_ARGS__); \
                      else { fprintf(stderr, "nbd_client: " __VA_ARGS__); fputc('\n', stderr); } } while (0)

/* --- the server --- */

static int get(int fd, void *buf, size_t n) {
    for (char *p = buf; n;) {
        ssize_t r = read(fd, p, n);
        if (r < 0 && errno == EINTR) continue;
        if (r <= 0) return -1;
        p += r;
        n -= (size_t)r;
    }
    return 0;
}

static int put(int fd, const void *buf, size_t n) {
    for (const char *p = buf; n;) {
        ssize_t r = send(fd, p, n, MSG_NOSIGNAL);
        if (r < 0 && errno == EINTR) continue;
        if (r <= 0) return -1;
        p += r;
        n -= (size_t)r;
    }
    return 0;
}

static uint16_t be16(const uint8_t *p) { return (uint16_t)(p[0] << 8 | p[1]); }
static uint32_t be32(const uint8_t *p) { return (uint32_t)be16(p) << 16 | be16(p + 2); }
static uint64_t be64(const uint8_t *p) { return (uint64_t)be32(p) << 32 | be32(p + 4); }
static void wr32(uint8_t *p, uint32_t v) { v = htonl(v); memcpy(p, &v, 4); }

static int dial(const char *host, const char *port) {
    struct addrinfo hint = { .ai_family = AF_UNSPEC, .ai_socktype = SOCK_STREAM }, *list, *a;
    struct timeval tv = { .tv_sec = NET_TIMEOUT };
    int fd = -1, e = getaddrinfo(host, port, &hint, &list);
    if (e) { say("%s: %s", host, gai_strerror(e)); return -1; }
    for (a = list; a; a = a->ai_next) {
        fd = socket(a->ai_family, SOCK_STREAM | SOCK_CLOEXEC, 0);
        if (fd < 0) continue;
        setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));   /* also bounds connect() */
        setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
        if (connect(fd, a->ai_addr, a->ai_addrlen) == 0) break;
        e = errno;
        close(fd);
        fd = -1;
    }
    freeaddrinfo(list);
    if (fd < 0) say("%s port %s: %s", host, port, strerror(e ? e : errno));
    return fd;
}

/* the fixed newstyle handshake up to the transmission phase (NBD_OPT_GO) */
static int handshake(int fd, const char *name, struct export *ex) {
    uint8_t b[1024];
    size_t len = strlen(name);
    int have = 0;
    if (len > 255) { say("the export name is too long"); return -1; }
    if (get(fd, b, 18) || memcmp(b, "NBDMAGICIHAVEOPT", 16) || !(be16(b + 16) & FIXED_NEWSTYLE)) {
        say("not an NBD server (or a too old one)");
        return -1;
    }
    wr32(b, FIXED_NEWSTYLE | (be16(b + 16) & NO_ZEROES));
    memcpy(b + 4, "IHAVEOPT", 8);
    wr32(b + 12, OPT_GO);
    wr32(b + 16, (uint32_t)(4 + len + 4));
    wr32(b + 20, (uint32_t)len);
    memcpy(b + 24, name, len);
    memcpy(b + 24 + len, "\0\1\0\3", 4);   /* one information request: the block size */
    if (put(fd, b, 28 + len)) goto lost;
    memset(ex, 0, sizeof(*ex));
    ex->block = 512;
    for (;;) {
        uint32_t type, n;
        if (get(fd, b, 20)) goto lost;
        type = be32(b + 12);
        n = be32(b + 16);
        if (be64(b) != REP_MAGIC || be32(b + 8) != OPT_GO || n > sizeof(b) - 1) {
            say("unexpected answer of the server");
            return -1;
        }
        if (get(fd, b, n)) goto lost;
        if (type & REP_ERROR) {
            b[n] = 0;
            say("the server refuses export '%s' (error %u%s%s)", name, type & ~REP_ERROR, n ? ": " : "", (char *)b);
            return -1;
        }
        if (type == REP_ACK) break;
        if (type != REP_INFO || n < 2) continue;
        if (be16(b) == INFO_EXPORT && n >= 12) {
            ex->size = be64(b + 2);
            ex->flags = be16(b + 10);
            have = 1;
        } else if (be16(b) == INFO_BLOCK_SIZE && n >= 14 && be32(b + 2) > 512) {
            ex->block = be32(b + 2);
        }
    }
    if (!have || ex->size == 0) { say("the server gave no size for export '%s'", name); return -1; }
    return 0;
lost:
    say("the server closed the connection or does not answer");
    return -1;
}

static int open_export(const char *host, const char *port, const char *name, struct export *ex) {
    struct timeval none = { 0 };
    int on = 1, idle = 10, every = 5, count = 3, fd = dial(host, port);
    if (fd < 0) return -1;
    if (handshake(fd, name, ex)) { close(fd); return -1; }
    /* from here on the kernel uses the socket: its own time limits, and a dead peer is noticed
     * also while nothing is read or written */
    setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &none, sizeof(none));
    setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &none, sizeof(none));
    setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &on, sizeof(on));
    setsockopt(fd, SOL_SOCKET, SO_KEEPALIVE, &on, sizeof(on));
    setsockopt(fd, IPPROTO_TCP, TCP_KEEPIDLE, &idle, sizeof(idle));
    setsockopt(fd, IPPROTO_TCP, TCP_KEEPINTVL, &every, sizeof(every));
    setsockopt(fd, IPPROTO_TCP, TCP_KEEPCNT, &count, sizeof(count));
    return fd;
}

/* --- the kernel (generic netlink) --- */

struct msg {
    struct nlmsghdr n;
    struct genlmsghdr g;
    char data[512];
};

static struct nlattr *attr(struct msg *m, int type, const void *data, size_t len) {
    struct nlattr *a = (struct nlattr *)((char *)m + NLMSG_ALIGN(m->n.nlmsg_len));
    a->nla_type = (uint16_t)type;
    a->nla_len = (uint16_t)(NLA_HDRLEN + len);
    if (len) memcpy((char *)a + NLA_HDRLEN, data, len);
    m->n.nlmsg_len = NLMSG_ALIGN(m->n.nlmsg_len) + NLA_ALIGN(a->nla_len);
    return a;
}
static void attr32(struct msg *m, int type, uint32_t v) { attr(m, type, &v, sizeof(v)); }
static void attr64(struct msg *m, int type, uint64_t v) { attr(m, type, &v, sizeof(v)); }
static void nest_end(struct msg *m, struct nlattr *a) {
    a->nla_len = (uint16_t)((char *)m + m->n.nlmsg_len - (char *)a);
}

/* the attribute TYPE among the LEN bytes at A, NULL without it */
static const struct nlattr *find(const void *a, size_t len, int type) {
    const char *p = a;
    while (len >= NLA_HDRLEN) {
        const struct nlattr *at = (const struct nlattr *)p;
        size_t step = NLA_ALIGN(at->nla_len);
        if (at->nla_len < NLA_HDRLEN || at->nla_len > len) break;
        if ((at->nla_type & NLA_TYPE_MASK) == type) return at;
        if (step >= len) break;
        p += step;
        len -= step;
    }
    return NULL;
}
#define ATTR_DATA(a) ((const char *)(a) + NLA_HDRLEN)
#define ATTRS(m) ((const char *)&(m)->g + GENL_HDRLEN)
#define ATTRS_LEN(m) ((m)->n.nlmsg_len - NLMSG_HDRLEN - GENL_HDRLEN)

static int nl_open(void) {
    struct sockaddr_nl sa = { .nl_family = AF_NETLINK };
    int fd = socket(AF_NETLINK, SOCK_RAW | SOCK_CLOEXEC, NETLINK_GENERIC);
    if (fd >= 0 && bind(fd, (struct sockaddr *)&sa, sizeof(sa))) { close(fd); fd = -1; }
    if (fd < 0) say("netlink: %s", strerror(errno));
    return fd;
}

static void start(struct msg *m, uint16_t family, uint8_t cmd) {
    memset(m, 0, sizeof(*m));
    m->n.nlmsg_len = NLMSG_LENGTH(GENL_HDRLEN);
    m->n.nlmsg_type = family;
    m->n.nlmsg_flags = NLM_F_REQUEST | NLM_F_ACK;
    m->g.cmd = cmd;
    m->g.version = 1;
}

/* sends M and waits for its acknowledgement; ANSWER (may be NULL) gets a message that comes
 * before it. 0, or the kernel's error number */
static int call(int fd, struct msg *m, void *answer, size_t size) {
    static uint32_t seq;
    union { struct nlmsghdr n; char b[4096]; } in;
    m->n.nlmsg_seq = ++seq;
    if (send(fd, m, m->n.nlmsg_len, 0) < 0) return errno;
    for (;;) {
        ssize_t r = recv(fd, &in, sizeof(in), 0);
        struct nlmsghdr *h = &in.n;
        if (r < 0) {
            if (errno == EINTR) continue;
            return errno;
        }
        for (int left = (int)r; NLMSG_OK(h, left); h = NLMSG_NEXT(h, left)) {
            if (h->nlmsg_seq != seq) continue;
            if (h->nlmsg_type == NLMSG_ERROR) return -((struct nlmsgerr *)NLMSG_DATA(h))->error;
            if (answer) memcpy(answer, h, h->nlmsg_len < size ? h->nlmsg_len : size);
        }
    }
}

/* the number of the nbd family and of its multicast group (0: the module is not loaded) */
static uint16_t family(int fd, uint32_t *group) {
    struct msg m;
    union { struct msg m; char b[4096]; } in;
    const struct nlattr *id, *groups, *g;
    memset(&in, 0, sizeof(in));
    start(&m, GENL_ID_CTRL, CTRL_CMD_GETFAMILY);
    attr(&m, CTRL_ATTR_FAMILY_NAME, NBD_GENL_FAMILY_NAME, sizeof(NBD_GENL_FAMILY_NAME));
    if (call(fd, &m, &in, sizeof(in)) || in.m.n.nlmsg_len < NLMSG_LENGTH(GENL_HDRLEN) ||
        !(id = find(ATTRS(&in.m), ATTRS_LEN(&in.m), CTRL_ATTR_FAMILY_ID))) {
        say("the kernel has no nbd (modprobe nbd)");
        return 0;
    }
    if ((groups = find(ATTRS(&in.m), ATTRS_LEN(&in.m), CTRL_ATTR_MCAST_GROUPS)) &&
        (g = find(ATTR_DATA(groups), groups->nla_len - NLA_HDRLEN, 1)) &&   /* nbd has one group */
        (g = find(ATTR_DATA(g), g->nla_len - NLA_HDRLEN, CTRL_ATTR_MCAST_GRP_ID)))
        memcpy(group, ATTR_DATA(g), sizeof(*group));
    return *(const uint16_t *)ATTR_DATA(id);
}

static void add_socket(struct msg *m, int sock) {
    struct nlattr *list = attr(m, NBD_ATTR_SOCKETS | NLA_F_NESTED, NULL, 0);
    struct nlattr *item = attr(m, NBD_SOCK_ITEM | NLA_F_NESTED, NULL, 0);
    attr32(m, NBD_SOCK_FD, (uint32_t)sock);
    nest_end(m, item);
    nest_end(m, list);
}

/* the process that connected the device, as the kernel names it */
static long owner;

/* "connect ... LINK TARGET": LINK points to TARGET while the server answers (net_disk.sh) */
static const char *ready, *ready_to;

/* whether /dev/nbd<INDEX> still has the connection this process made: it has no pid once
 * "disconnect" took it away, and another one after the next "connect", maybe to another export */
static int alive(uint32_t index) {
    char path[48];
    long pid = 0;
    FILE *f;
    snprintf(path, sizeof(path), "/sys/block/nbd%u/pid", index);
    if (!(f = fopen(path, "re"))) return 0;
    if (fscanf(f, "%ld", &pid) != 1) pid = 0;
    fclose(f);
    return pid == owner;
}

/* after a "link dead": a new connection for the kernel. -1 when the device is gone */
static int reconnect(int nl, uint16_t fam, char **to, uint32_t index, const struct export *old) {
    static int was_ready;   /* also through two losses in a row */
    say("nbd%u: lost the server, connecting again", index);
    if (ready && unlink(ready) == 0) was_ready = 1;
    for (; alive(index); sleep(RETRY)) {
        struct export ex;
        struct msg m;
        int err, sock = open_export(to[0], to[1], to[2], &ex);
        if (sock < 0) continue;
        if (ex.size != old->size || ((ex.flags ^ old->flags) & FLAG_READ_ONLY)) {
            say("nbd%u: the export is not the same any more, not used", index);
            close(sock);
            continue;
        }
        if (!alive(index)) { close(sock); break; }   /* the server can take long to answer */
        start(&m, fam, NBD_CMD_RECONFIGURE);
        attr32(&m, NBD_ATTR_INDEX, index);
        add_socket(&m, sock);
        err = call(nl, &m, NULL, 0);
        close(sock);   /* the kernel holds its own reference */
        if (err == 0) {
            say("nbd%u: connected again", index);
            if (was_ready && symlink(ready_to, ready) == 0) was_ready = 0;
            return 0;
        }
        say("nbd%u: %s", index, strerror(err));
    }
    return -1;
}

static int keep(int nl, int events, uint16_t fam, char **to, uint32_t index, const struct export *ex) {
    while (alive(index)) {
        struct pollfd p = { .fd = events, .events = POLLIN };
        union { struct msg m; char b[4096]; } in;
        const struct nlattr *a;
        ssize_t r;
        if (poll(&p, 1, 10000) <= 0) continue;
        r = recv(events, &in, sizeof(in), 0);
        if (r < 0) {
            /* messages were lost: one of them may be ours. The kernel drops a socket it does not need */
            if (errno == ENOBUFS && reconnect(nl, fam, to, index, ex)) break;
            continue;
        }
        if ((size_t)r < NLMSG_LENGTH(GENL_HDRLEN) || in.m.n.nlmsg_len > (size_t)r ||
            in.m.n.nlmsg_type != fam || in.m.g.cmd != NBD_CMD_LINK_DEAD) continue;
        a = find(ATTRS(&in.m), ATTRS_LEN(&in.m), NBD_ATTR_INDEX);
        if (a && *(const uint32_t *)ATTR_DATA(a) == index && reconnect(nl, fam, to, index, ex)) break;
    }
    say("nbd%u: disconnected", index);
    return 0;
}

static int do_connect(char **to, uint32_t index, uint64_t hold) {
    struct export ex;
    struct msg m;
    uint32_t group = 0;
    uint16_t fam;
    int err, sock, nl = nl_open(), events = nl_open();
    if (nl < 0 || events < 0 || !(fam = family(nl, &group))) return 1;
    /* before the device is there: no "link dead" is missed */
    if (!group || setsockopt(events, SOL_NETLINK, NETLINK_ADD_MEMBERSHIP, &group, sizeof(group))) {
        say("no messages from the kernel's nbd: %s", strerror(errno));
        return 1;
    }
    if ((sock = open_export(to[0], to[1], to[2], &ex)) < 0) return 1;
    if (!(ex.flags & (FLAG_FLUSH | FLAG_READ_ONLY)))
        say("warning: the server has no flush: a power cut can damage the file system");
    start(&m, fam, NBD_CMD_CONNECT);
    attr32(&m, NBD_ATTR_INDEX, index);
    attr64(&m, NBD_ATTR_SIZE_BYTES, ex.size);
    attr64(&m, NBD_ATTR_BLOCK_SIZE_BYTES, ex.block);
    attr64(&m, NBD_ATTR_SERVER_FLAGS, ex.flags);
    attr64(&m, NBD_ATTR_TIMEOUT, IO_TIMEOUT);
    attr64(&m, NBD_ATTR_DEAD_CONN_TIMEOUT, hold);
    add_socket(&m, sock);
    err = call(nl, &m, NULL, 0);
    close(sock);
    if (err) { say("nbd%u: %s", index, strerror(err)); return 1; }
    printf("/dev/nbd%u %llu bytes%s\n", index, (unsigned long long)ex.size,
           ex.flags & FLAG_READ_ONLY ? " read-only" : "");
    fflush(stdout);
    owner = getpid();   /* daemon() goes on in another process */
    if (daemon(0, 0)) { say("daemon: %s", strerror(errno)); return 1; }
    quiet = 1;
    openlog("nbd_client", 0, LOG_DAEMON);
    return keep(nl, events, fam, to, index, &ex);
}

static int do_disconnect(uint32_t index) {
    struct msg m;
    uint32_t group;
    uint16_t fam;
    int err, nl = nl_open();
    if (nl < 0 || !(fam = family(nl, &group))) return 1;
    start(&m, fam, NBD_CMD_DISCONNECT);
    attr32(&m, NBD_ATTR_INDEX, index);
    if ((err = call(nl, &m, NULL, 0))) { say("nbd%u: %s", index, strerror(err)); return 1; }
    return 0;
}

/* a number from 0 to MAX, else -1 */
static long number(const char *s, long max) {
    char *end;
    long v = strtol(s, &end, 10);
    return *s && !*end && v >= 0 && v <= max ? v : -1;
}

int main(int argc, char **argv) {
    signal(SIGPIPE, SIG_IGN);
    if (argc == 5 && !strcmp(argv[1], "probe")) {
        struct export ex;
        int fd = open_export(argv[2], argv[3], argv[4], &ex);
        if (fd < 0) return 1;
        close(fd);
        printf("size=%llu readonly=%d flush=%d block=%u\n", (unsigned long long)ex.size,
               !!(ex.flags & FLAG_READ_ONLY), !!(ex.flags & FLAG_FLUSH), ex.block);
        return 0;
    }
    if ((argc == 6 || argc == 7 || argc == 9) && !strcmp(argv[1], "connect")) {
        long index = number(argv[5], 15), hold = argc >= 7 ? number(argv[6], 86400) : 120;
        if (argc == 9) { ready = argv[7]; ready_to = argv[8]; }
        if (index >= 0 && hold > 0) return do_connect(argv + 2, (uint32_t)index, (uint64_t)hold);
    }
    if (argc == 3 && !strcmp(argv[1], "disconnect") && number(argv[2], 15) >= 0)
        return do_disconnect((uint32_t)number(argv[2], 15));
    fprintf(stderr, "usage: nbd_client probe HOST PORT EXPORT\n"
                    "       nbd_client connect HOST PORT EXPORT INDEX [SECONDS [LINK TARGET]]\n"
                    "       nbd_client disconnect INDEX\n");
    return 2;
}
