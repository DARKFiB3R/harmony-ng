/*
 * Unit test of the mDNS packet builder and parser (payload/source/hub_mdns.c): the response
 * bytes for PTR, SRV, TXT and A checked against a reference assembled here by hand, including
 * name compression; the probe packet; the TXT builder; the query parser (questions, QU bit,
 * known answers, compressed names). And the search for the other Hubs: the question, and what is
 * read from the answers, malformed and hostile ones included.
 *
 * Build: gcc -Wall -Wextra -O2 -Ipayload/source tests/test_mdns_packet.c payload/source/hub_mdns.c \
 *            <stubs> -o test_mdns_packet
 */
#include "hub_mdns.h"
#include "hub_info.h"
#include "http_auth.h"
#include "hub_network_util.h"

#include <netinet/in.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>

/* Stubs for the responder's environment (not exercised here) */
static unsigned test_ram_mb;
unsigned hub_info_ram_mb(void) { return test_ram_mb; }
const char *hub_info_id(void) { return "20140101120000-000001"; }
void hub_info_init(const char *p) { (void)p; }
int hub_info_id_is_fallback(void) { return 0; }
cJSON *hub_info_capabilities(void) { return cJSON_CreateArray(); }
void hub_info_add_status_fields(cJSON *o, const struct hub_settings *s) { (void)o; (void)s; }
int load_user_accounts(struct user_account *u, int m, int *en) { (void)u; (void)m; if (en) *en = 0; return 0; }
void daemon_get_mqtt_info(char *h, size_t hl, int *p, char *b, size_t bl, int *c) {
    if (h && hl) h[0] = '\0';
    if (p) *p = 1883;
    if (b && bl) b[0] = '\0';
    if (c) *c = 0;
}
void net_get_network_details(char *i, size_t il, char *g, size_t gl, char *m, size_t ml, char *mac, size_t macl) {
    (void)il; (void)gl; (void)ml; (void)macl; i[0] = g[0] = m[0] = mac[0] = '\0';
}
void net_get_iface_ip_mask_mac(const char *n, char *ip, size_t il, char *m, size_t ml, char *mac, size_t macl) {
    (void)n; (void)il; (void)ml; (void)macl; ip[0] = m[0] = mac[0] = '\0';
}
/* The links of this Hub in the search tests: 192.168.1.0/24, and 169.254.0.0/16 when test_link_local */
static int test_link_local;
static int test_links_read;
int net_source_is_local(const struct sockaddr_in *from) {
    const uint8_t *ip = (const uint8_t *)&from->sin_addr.s_addr;
    test_links_read++;
    return (ip[0] == 192 && ip[1] == 168 && ip[2] == 1) || (test_link_local && ip[0] == 169 && ip[1] == 254);
}
int net_source_is_private(const struct sockaddr_in *from) {
    const uint8_t *ip = (const uint8_t *)&from->sin_addr.s_addr;
    return ip[0] == 10 || (ip[0] == 192 && ip[1] == 168);
}
int config_store_get_settings(struct hub_settings *s) { memset(s, 0, sizeof(*s)); s->mdns_enabled = 1; return 0; }

static int g_failures;
#define CHECK(cond, msg) do { if (!(cond)) { g_failures++; printf("  FAIL %s (line %d)\n", msg, __LINE__); } } while (0)

/* Reference packet writer (independent of the implementation) */
static size_t ref_name(uint8_t *out, const char *name) {
    size_t n = 0;
    const char *s = name;
    while (*s) {
        const char *dot = strchr(s, '.');
        size_t l = dot ? (size_t)(dot - s) : strlen(s);
        out[n++] = (uint8_t)l;
        memcpy(out + n, s, l);
        n += l;
        s = dot ? dot + 1 : s + l;
    }
    out[n++] = 0;
    return n;
}
static size_t ref_u16(uint8_t *o, uint16_t v) { o[0] = (uint8_t)(v >> 8); o[1] = (uint8_t)v; return 2; }
static size_t ref_u32(uint8_t *o, uint32_t v) { ref_u16(o, (uint16_t)(v >> 16)); ref_u16(o + 2, (uint16_t)v); return 4; }

static void dump_diff(const uint8_t *a, const uint8_t *b, size_t n) {
    for (size_t i = 0; i < n; i++) {
        if (a[i] != b[i]) {
            printf("    first difference at byte %zu: got %02x, expected %02x\n", i, a[i], b[i]);
            return;
        }
    }
}

/* ---- the search for the other Hubs ---- */
#define SVC "_harmony-ng._tcp.local"
static const uint8_t SENDER[4] = { 192, 168, 1, 77 };
static mdns_hub_t test_self = { .id = "20140101120000-000001", .ip = { 192, 168, 1, 20 }, .port = 8089 };

/* An answer put together record by record */
typedef struct { uint8_t b[4096]; size_t n; unsigned rrs; } answer_t;

static void answer_start(answer_t *a) {
    memset(a, 0, sizeof(*a));
    a->b[2] = 0x84;
    a->n = 12;
}
static void answer_rr(answer_t *a, const char *name, uint16_t type, const void *rdata, size_t len) {
    a->n += ref_name(a->b + a->n, name);
    a->n += ref_u16(a->b + a->n, type);
    a->n += ref_u16(a->b + a->n, 0x8001);
    a->n += ref_u32(a->b + a->n, 120);
    a->n += ref_u16(a->b + a->n, (uint16_t)len);
    memcpy(a->b + a->n, rdata, len);
    a->n += len;
    ref_u16(a->b + 6, (uint16_t)++a->rrs);
}
static void answer_ptr(answer_t *a, const char *instance) {
    uint8_t rd[300];
    answer_rr(a, SVC, 12, rd, ref_name(rd, instance));
}
static void answer_srv(answer_t *a, const char *instance, uint16_t port, const char *host) {
    uint8_t rd[300] = { 0 };
    ref_u16(rd + 4, port);
    answer_rr(a, instance, 33, rd, 6 + ref_name(rd + 6, host));
}
static void answer_a(answer_t *a, const char *host, int b0, int b1, int b2, int b3) {
    uint8_t ip[4] = { (uint8_t)b0, (uint8_t)b1, (uint8_t)b2, (uint8_t)b3 };
    answer_rr(a, host, 1, ip, 4);
}
/* items: the strings of the record, up to a NULL */
static void answer_txt(answer_t *a, const char *instance, const char *const *items) {
    uint8_t rd[1024];
    size_t n = 0;
    for (; *items; items++) {
        size_t l = strlen(*items);
        rd[n++] = (uint8_t)l;
        memcpy(rd + n, *items, l);
        n += l;
    }
    answer_rr(a, instance, 16, rd, n);
}
#define TXT(...) (const char *const[]){ __VA_ARGS__, NULL }

/* Parses the packet at the very end of a page before one that cannot be read: a byte read past it
 * ends the test */
static int parse_at_edge(const uint8_t *pkt, size_t len, const uint8_t from[4], mdns_hub_t *hubs, int count, int cap) {
    static uint8_t *edge;
    size_t page = (size_t)sysconf(_SC_PAGESIZE);
    if (!edge) {
        uint8_t *m = mmap(NULL, 3 * page, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
        if (m == MAP_FAILED || mprotect(m + 2 * page, page, PROT_NONE) != 0) { perror("mmap"); exit(1); }
        edge = m + 2 * page;
    }
    memcpy(edge - len, pkt, len);
    return mdns_parse_hubs(edge - len, len, from, &test_self, hubs, count, cap);
}
static int parse_answer(const answer_t *a, mdns_hub_t *hubs) {
    memset(hubs, 0xAA, MDNS_FIND_MAX * sizeof(hubs[0]));
    return parse_at_edge(a->b, a->n, SENDER, hubs, 0, MDNS_FIND_MAX);
}
static int ip_is(const mdns_hub_t *h, int a, int b, int c, int d) {
    return h->ip[0] == a && h->ip[1] == b && h->ip[2] == c && h->ip[3] == d;
}
/* Strict UTF-8 without control characters, within the field */
static int text_ok(const char *s, size_t cap) {
    size_t n = strnlen(s, cap);
    if (n == cap) return 0;
    for (size_t i = 0; i < n;) {
        unsigned char c = (unsigned char)s[i];
        size_t l = c < 0x80 ? 1 : c >= 0xC2 && c < 0xE0 ? 2 : c >= 0xE0 && c < 0xF0 ? 3 : c >= 0xF0 && c < 0xF5 ? 4 : 0;
        if (!l || c < 0x20 || c == 0x7F || i + l > n) return 0;
        for (size_t k = 1; k < l; k++) if (((unsigned char)s[i + k] & 0xC0) != 0x80) return 0;
        i += l;
    }
    return 1;
}
/* The name shown for one TXT name (NULL: no TXT record), of a Hub with the instance name "Den" */
static const char *shown_name(const char *item) {
    static mdns_hub_t hubs[MDNS_FIND_MAX];
    answer_t a;
    answer_start(&a);
    answer_ptr(&a, "Den." SVC);
    answer_srv(&a, "Den." SVC, 8089, "den.local");
    if (item) answer_txt(&a, "Den." SVC, TXT("id=den", item));
    return parse_answer(&a, hubs) == 1 && text_ok(hubs[0].name, sizeof(hubs[0].name)) ? hubs[0].name : "(no Hub)";
}

static void test_find_question(void) {
    uint8_t ref[64], pkt[64];
    size_t n = ref_u16(ref, 0x4E47);
    n += ref_u16(ref + n, 0); n += ref_u16(ref + n, 1);
    n += ref_u16(ref + n, 0); n += ref_u16(ref + n, 0); n += ref_u16(ref + n, 0);
    n += ref_name(ref + n, SVC);
    n += ref_u16(ref + n, 12); n += ref_u16(ref + n, 1);
    int len = mdns_build_find(pkt, sizeof(pkt));
    CHECK(len == (int)n && memcmp(pkt, ref, n) == 0, "search question: PTR of the service, class IN");
    CHECK(mdns_build_find(pkt, n - 1) == -1 && mdns_build_find(pkt, 8) == -1, "search question: small buffer refused");
}

static void test_find_answers(void) {
    mdns_hub_t hubs[MDNS_FIND_MAX];
    /* what this firmware's own responder sends */
    mdns_info_t den;
    memset(&den, 0, sizeof(den));
    snprintf(den.instance, sizeof(den.instance), "Den." SVC);
    snprintf(den.hostname, sizeof(den.hostname), "harmony-ng-den.local");
    den.port = 8089;
    den.ip[0] = 192; den.ip[1] = 168; den.ip[2] = 1; den.ip[3] = 21;
    den.txt_len = mdns_build_txt(den.txt, sizeof(den.txt), "den", "4.1.1", 2, 0, 1, "harmony/hub", 0, "Wohnzimmer Süd");
    answer_t a;
    int len = mdns_build_response(&den, MDNS_R_PTR, MDNS_R_SRV | MDNS_R_TXT | MDNS_R_A, 0, 0x4E47, a.b, sizeof(a.b));
    CHECK(len > 0, "a Hub's answer built");
    a.n = (size_t)len;
    CHECK(parse_answer(&a, hubs) == 1, "a Hub's own answer names one Hub");
    CHECK(strcmp(hubs[0].id, "den") == 0 && strcmp(hubs[0].name, "Wohnzimmer Süd") == 0 &&
          strcmp(hubs[0].version, "4.1.1") == 0 && hubs[0].port == 8089 && ip_is(&hubs[0], 192, 168, 1, 21),
          "id, name, version, port and address of the answer");
    /* the question goes out twice: the second answer adds nothing */
    CHECK(parse_at_edge(a.b, a.n, SENDER, hubs, 1, MDNS_FIND_MAX) == 1, "a second answer of the same Hub is merged");
    /* cut anywhere, it is no answer at all; the Hubs found before stay */
    int cut_ok = 1;
    for (size_t n = 0; n < a.n; n++) {
        if (parse_at_edge(a.b, n, SENDER, hubs, 0, MDNS_FIND_MAX) != 0) cut_ok = 0;
        if (parse_at_edge(a.b, n, SENDER, hubs, 3, MDNS_FIND_MAX) != 3) cut_ok = 0;
    }
    CHECK(cut_ok, "an answer cut at any byte adds no Hub");
    /* every byte of it changed: no read past the packet, and only clean texts */
    int clean = 1;
    for (size_t i = 0; i < a.n; i++) {
        for (int v = 0; v < 256; v++) {
            answer_t b = a;
            b.b[i] = (uint8_t)v;
            int n = parse_answer(&b, hubs);
            if (n < 0 || n > MDNS_FIND_MAX) clean = 0;
            for (int k = 0; k < n && k < MDNS_FIND_MAX; k++) {
                if (!text_ok(hubs[k].name, sizeof(hubs[k].name)) || !text_ok(hubs[k].id, sizeof(hubs[k].id)) ||
                    !text_ok(hubs[k].version, sizeof(hubs[k].version)) || !hubs[k].name[0] || !hubs[k].port ||
                    hubs[k].ip[0] == 0 || hubs[k].ip[0] == 127 || hubs[k].ip[0] >= 224) clean = 0;
            }
        }
    }
    CHECK(clean, "an answer with any one byte changed gives clean texts and usable addresses");

    a.b[2] = 0;
    CHECK(parse_answer(&a, hubs) == 0, "a question is no answer");
    a.b[2] = 0x84;
    snprintf(test_self.id, sizeof(test_self.id), "den");
    CHECK(parse_answer(&a, hubs) == 0, "this Hub itself is left out, by its id");
    snprintf(test_self.id, sizeof(test_self.id), "20140101120000-000001");

    /* two Hubs in one packet, records in another order, another service among them */
    answer_start(&a);
    answer_a(&a, "study.local", 192, 168, 1, 23);
    answer_txt(&a, "Study." SVC, TXT("NAME=Study room", "id=study"));
    answer_a(&a, "den.local", 192, 168, 1, 22);
    answer_srv(&a, "Den." SVC, 9000, "den.local");
    answer_ptr(&a, "Den." SVC);
    answer_srv(&a, "study." SVC, 8089, "STUDY.local");
    answer_ptr(&a, "Printer._ipp._tcp.local");
    answer_ptr(&a, "Study." SVC);
    CHECK(parse_answer(&a, hubs) == 2, "two Hubs of one packet, records in any order");
    CHECK(strcmp(hubs[0].name, "Den") == 0 && !hubs[0].id[0] && !hubs[0].version[0] && hubs[0].port == 9000 &&
          ip_is(&hubs[0], 192, 168, 1, 22), "without a TXT record: the instance name, no version, another port");
    CHECK(strcmp(hubs[1].name, "Study room") == 0 && ip_is(&hubs[1], 192, 168, 1, 23), "names and keys in any case");
    /* the same records after a question that is repeated in the answer */
    memmove(a.b + 12 + 28, a.b + 12, a.n - 12);
    size_t q = 12 + ref_name(a.b + 12, SVC);
    q += ref_u16(a.b + q, 12); q += ref_u16(a.b + q, 1);
    CHECK(q == 40, "question of 28 bytes");
    a.n += 28;
    ref_u16(a.b + 4, 1);
    CHECK(parse_answer(&a, hubs) == 2, "an answer that repeats the question");

    /* records left out */
    answer_start(&a);
    answer_srv(&a, "Den." SVC, 8089, "den.local");
    answer_a(&a, "den.local", 192, 168, 1, 22);
    CHECK(parse_answer(&a, hubs) == 0, "no PTR: not a Hub of the service");
    answer_start(&a);
    answer_ptr(&a, "Den." SVC);
    answer_txt(&a, "Den." SVC, TXT("id=den", "name=Den"));
    answer_a(&a, "den.local", 192, 168, 1, 22);
    CHECK(parse_answer(&a, hubs) == 0, "no SRV: left out");
    answer_srv(&a, "Den." SVC, 0, "den.local");
    CHECK(parse_answer(&a, hubs) == 0, "port 0: left out");
    answer_start(&a);
    answer_ptr(&a, "Den." SVC);
    answer_srv(&a, "Den." SVC, 8089, "den.local");
    answer_a(&a, "other.local", 192, 168, 1, 99);
    CHECK(parse_answer(&a, hubs) == 1 && ip_is(&hubs[0], 192, 168, 1, 77), "no A record of its host: the sender's address");
    answer_start(&a);
    answer_ptr(&a, SVC);
    answer_srv(&a, SVC, 8089, "den.local");
    CHECK(parse_answer(&a, hubs) == 0, "the service itself is no instance");

    answer_start(&a);
    answer_ptr(&a, "Den._harmony-xx._tcp.local");
    answer_srv(&a, "Den._harmony-xx._tcp.local", 8089, "den.local");
    CHECK(parse_answer(&a, hubs) == 0, "an instance of another service");
    answer_start(&a);
    uint8_t to_den[64];
    size_t to_len = ref_name(to_den, "Den." SVC);
    answer_rr(&a, "_ipp._tcp.local", 12, to_den, to_len);
    answer_rr(&a, SVC, 5, to_den, to_len);
    answer_srv(&a, "Den." SVC, 8089, "den.local");
    CHECK(parse_answer(&a, hubs) == 0, "only a PTR record, and only the service's, names a Hub");

    /* two SRV and two TXT records of one instance: the first of each counts */
    answer_start(&a);
    answer_ptr(&a, "Den." SVC);
    answer_srv(&a, "Den." SVC, 8089, "den.local");
    answer_srv(&a, "Den." SVC, 9000, "other.local");
    answer_txt(&a, "Den." SVC, TXT("name=First"));
    answer_txt(&a, "Den." SVC, TXT("name=Second"));
    answer_a(&a, "other.local", 192, 168, 1, 23);
    answer_a(&a, "den.local", 192, 168, 1, 22);
    CHECK(parse_answer(&a, hubs) == 1 && hubs[0].port == 8089 && ip_is(&hubs[0], 192, 168, 1, 22) &&
          strcmp(hubs[0].name, "First") == 0, "the first of two SRV and TXT records");

    /* also when the first SRV record has no port: the second does not take its place */
    answer_start(&a);
    answer_ptr(&a, "Den." SVC);
    answer_srv(&a, "Den." SVC, 0, "den.local");
    answer_srv(&a, "Den." SVC, 9000, "other.local");
    answer_a(&a, "other.local", 192, 168, 1, 23);
    CHECK(parse_answer(&a, hubs) == 0, "a first SRV record with port 0 is not replaced by the second");

    /* names that never end */
    uint8_t loop[] = { 0, 0, 0x84, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0xC0, 12, 0, 12, 0, 1, 0, 0, 0, 0, 0, 0 };
    CHECK(parse_at_edge(loop, sizeof(loop), SENDER, hubs, 0, MDNS_FIND_MAX) == 0, "a record name that points at itself");
    answer_start(&a);
    answer_ptr(&a, "Den." SVC);
    uint8_t self[2] = { (uint8_t)(0xC0 | ((a.n + 24 + 10) >> 8)), (uint8_t)(a.n + 24 + 10) };
    answer_rr(&a, SVC, 12, self, 2);
    answer_srv(&a, "Den." SVC, 8089, "den.local");
    CHECK(parse_answer(&a, hubs) == 0, "an instance name that points at itself");
}

/* A packet with a complete Hub in it and one bad record adds none, wherever the bad one is */
static void test_find_malformed(void) {
    mdns_hub_t hubs[MDNS_FIND_MAX];
    for (int bad_first = 0; bad_first < 2; bad_first++) {
        for (int kind = 0; kind < 11; kind++) {
            answer_t a;
            answer_start(&a);
            for (int part = 0; part < 2; part++) {
                if (part != bad_first) {
                    uint8_t rd[8] = { 0, 0, 0, 0, 0x1F, 0x99, 3, 'b' };
                    if (kind == 0) answer_rr(&a, "Bad." SVC, 33, rd, 8);         /* SRV: goes on in the next record */
                    else if (kind == 1) answer_rr(&a, "Bad." SVC, 33, rd, 6);    /* SRV without a name */
                    else if (kind == 2) answer_rr(&a, "Bad." SVC, 33, rd, 3);    /* SRV without a port */
                    else if (kind == 3) answer_rr(&a, SVC, 12, rd + 6, 2);       /* PTR: goes on in the next record */
                    else if (kind == 4) answer_rr(&a, SVC, 12, "", 0);           /* PTR without a name */
                    else if (kind == 5) answer_rr(&a, SVC, 12, "\xC0", 1);       /* half a pointer */
                    else if (kind == 6) answer_rr(&a, SVC, 12, "\xFF\xFF", 2);     /* a pointer past the packet */
                    else if (kind == 7) answer_rr(&a, SVC, 12, "\0\0", 2);         /* more after the name */
                    else if (kind == 8) answer_rr(&a, "bad.local", 1, rd, 2);      /* half an address */
                    else if (kind == 9) answer_rr(&a, "Bad." SVC, 16, "\x03" "ab", 3); /* TXT: a string that goes on */
                    else answer_rr(&a, "bad.local", 1, rd, 5);                     /* more after the address */
                } else {
                    answer_ptr(&a, "Den." SVC);
                    answer_srv(&a, "Den." SVC, 8089, "den.local");
                    answer_txt(&a, "Den." SVC, TXT("id=den"));
                    answer_a(&a, "den.local", 192, 168, 1, 22);
                }
            }
            answer_a(&a, "z", 192, 168, 1, 23);
            if (parse_answer(&a, hubs) != 0) {
                g_failures++;
                printf("  FAIL a bad record of kind %d %s a complete Hub\n", kind, bad_first ? "before" : "after");
            }
        }
    }
    /* a complete Hub, then a record cut anywhere, or one that is counted but missing */
    answer_t a;
    answer_start(&a);
    answer_ptr(&a, "Den." SVC);
    answer_srv(&a, "Den." SVC, 8089, "den.local");
    size_t whole = a.n;
    answer_a(&a, "den.local", 192, 168, 1, 22);
    int cut_ok = 1;
    for (size_t n = whole; n < a.n; n++) cut_ok &= parse_at_edge(a.b, n, SENDER, hubs, 0, MDNS_FIND_MAX) == 0;
    CHECK(cut_ok, "a complete Hub before a record that is cut");
    CHECK(parse_answer(&a, hubs) == 1, "and the same packet whole");

    /* the SRV name of the Hub itself goes on in the next record */
    answer_start(&a);
    answer_ptr(&a, "Den." SVC);
    uint8_t rd[10] = { 0, 0, 0, 0, 0x1F, 0x99, 3, 'd', 'e', 'n' };
    answer_rr(&a, "Den." SVC, 33, rd, sizeof(rd));
    answer_a(&a, "local", 192, 168, 1, 22);
    CHECK(parse_answer(&a, hubs) == 0, "a host name that goes on after its record");

    /* a name that is a pointer ends within its record */
    answer_start(&a);
    size_t host_at = a.n;
    answer_a(&a, "den.local", 192, 168, 1, 22);
    size_t instance_at = a.n;
    uint8_t srv[8] = { 0, 0, 0, 0, 0x1F, 0x99 };
    ref_u16(srv + 6, (uint16_t)(0xC000 | host_at));
    answer_rr(&a, "Den." SVC, 33, srv, sizeof(srv));
    uint8_t ptr[2];
    ref_u16(ptr, (uint16_t)(0xC000 | instance_at));
    answer_rr(&a, SVC, 12, ptr, sizeof(ptr));
    CHECK(parse_answer(&a, hubs) == 1 && hubs[0].port == 8089 && ip_is(&hubs[0], 192, 168, 1, 22), "names as pointers");
}

static void test_find_addresses(void) {
    mdns_hub_t hubs[MDNS_FIND_MAX];
    const uint8_t loopback[4] = { 127, 0, 0, 1 };
    answer_t a;
    static const uint8_t bad[][4] = { { 127, 0, 0, 1 }, { 0, 0, 0, 0 }, { 224, 0, 0, 251 }, { 255, 255, 255, 255 } };
    for (size_t i = 0; i < sizeof(bad) / sizeof(bad[0]); i++) {
        answer_start(&a);
        answer_ptr(&a, "Den." SVC);
        answer_srv(&a, "Den." SVC, 8089, "den.local");
        answer_a(&a, "den.local", bad[i][0], bad[i][1], bad[i][2], bad[i][3]);
        CHECK(parse_answer(&a, hubs) == 1 && ip_is(&hubs[0], 192, 168, 1, 77), "an address of no host: the sender's");
        CHECK(parse_at_edge(a.b, a.n, loopback, hubs, 0, MDNS_FIND_MAX) == 0, "no usable address at all: left out");
    }
    /* one on a link of this Hub, else a private one, else the sender's: never a public one */
    answer_start(&a);
    answer_ptr(&a, "Den." SVC);
    answer_srv(&a, "Den." SVC, 8089, "den.local");
    answer_a(&a, "den.local", 169, 254, 7, 7);
    CHECK(parse_answer(&a, hubs) == 1 && ip_is(&hubs[0], 192, 168, 1, 77), "a link-local address of another link: the sender's");
    CHECK(parse_at_edge(a.b, a.n, loopback, hubs, 0, MDNS_FIND_MAX) == 1 && ip_is(&hubs[0], 169, 254, 7, 7),
          "a sender on this host (the test build): the address named");
    answer_a(&a, "den.local", 8, 8, 8, 8);
    answer_a(&a, "den.local", 8, 8, 4, 4);
    CHECK(parse_answer(&a, hubs) == 1 && ip_is(&hubs[0], 192, 168, 1, 77), "an address of another network: the sender's");
    CHECK(parse_at_edge(a.b, a.n, loopback, hubs, 0, MDNS_FIND_MAX) == 1 && ip_is(&hubs[0], 8, 8, 8, 8),
          "a sender on this host: before a link-local one, the first of two alike");
    answer_a(&a, "den.local", 10, 0, 20, 5);
    answer_a(&a, "den.local", 10, 0, 20, 6);
    CHECK(parse_answer(&a, hubs) == 1 && ip_is(&hubs[0], 10, 0, 20, 5), "a private address of another network: that one, the first of two alike");
    test_link_local = 1;
    CHECK(parse_answer(&a, hubs) == 1 && ip_is(&hubs[0], 169, 254, 7, 7), "a link-local address of this Hub's own link");
    test_link_local = 0;
    answer_a(&a, "den.local", 192, 168, 1, 22);
    answer_a(&a, "den.local", 192, 168, 1, 23);
    CHECK(parse_answer(&a, hubs) == 1 && ip_is(&hubs[0], 192, 168, 1, 22), "the first address on a link of this Hub, before the sender's");
    answer_start(&a);
    answer_ptr(&a, "Den." SVC);
    answer_srv(&a, "Den." SVC, 8089, "den.local");
    for (int i = 0; i < 5; i++) answer_a(&a, "den.local", 192, 168, 1, 22);
    test_links_read = 0;
    CHECK(parse_answer(&a, hubs) == 1 && test_links_read == 1, "the interfaces are not read again after it");
    /* a router passes on the answers of two Hubs of another network: both, not the router */
    answer_start(&a);
    answer_ptr(&a, "Den." SVC);
    answer_srv(&a, "Den." SVC, 8089, "den.local");
    answer_a(&a, "den.local", 10, 0, 20, 5);
    answer_ptr(&a, "Attic." SVC);
    answer_srv(&a, "Attic." SVC, 8089, "attic.local");
    answer_a(&a, "attic.local", 10, 0, 20, 6);
    CHECK(parse_answer(&a, hubs) == 2 && ip_is(&hubs[0], 10, 0, 20, 5) && ip_is(&hubs[1], 10, 0, 20, 6),
          "Hubs of another network by their own addresses");
    /* each address looked at reads the interfaces of this Hub: only the first 8 are */
    for (int before = 7; before <= 8; before++) {
        answer_start(&a);
        answer_ptr(&a, "Den." SVC);
        answer_srv(&a, "Den." SVC, 8089, "den.local");
        for (int i = 0; i < before; i++) answer_a(&a, "den.local", 8, 8, 0, 1 + i);
        answer_a(&a, "den.local", 192, 168, 1, 22);
        test_links_read = 0;
        CHECK(parse_answer(&a, hubs) == 1 && ip_is(&hubs[0], 192, 168, 1, before == 7 ? 22 : 77), "the first 8 addresses count");
        CHECK(test_links_read <= 9, "no more looks at the interfaces");
    }
}

/* A thread that got no CPU for a while between two looks at the clock: never a negative wait, which
 * poll() takes as "for ever" (the search, and every later one, would then hang) */
static void test_find_wait(void) {
    CHECK(mdns_find_wait(1, 0) == 500 && mdns_find_wait(1, 499) == 1, "until the second question");
    CHECK(mdns_find_wait(1, 500) == 0 && mdns_find_wait(1, 600) == 0, "the second question is due");
    CHECK(mdns_find_wait(2, 500) == 1500 && mdns_find_wait(2, 1999) == 1, "until the end");
    CHECK(mdns_find_wait(2, 2000) == 0 && mdns_find_wait(2, 1ull << 40) == 0 && mdns_find_wait(1, 1ull << 40) == 0,
          "past the end");
}

static void test_find_texts(void) {
#define BAD "\xEF\xBF\xBD"
    CHECK(strcmp(shown_name(NULL), "Den") == 0, "no TXT record: the instance name");
    CHECK(strcmp(shown_name("name="), "Den") == 0, "an empty name: the instance name");
    CHECK(strcmp(shown_name("name=   "), "Den") == 0, "a blank name: the instance name");
    CHECK(strcmp(shown_name("named=x"), "Den") == 0 && strcmp(shown_name("name"), "Den") == 0, "other keys are passed over");
    CHECK(strcmp(shown_name("name=  Living room "), "Living room") == 0, "no blanks around a name");
    CHECK(strcmp(shown_name("name=a=b"), "a=b") == 0, "a value with an equals sign");
    CHECK(strcmp(shown_name("name=Küche \xF0\x9F\x93\xBA 客厅"), "Küche \xF0\x9F\x93\xBA 客厅") == 0, "a name in any script");
    CHECK(strcmp(shown_name("name=a\nb\x1B[31mc\x7F"), "a" BAD "b" BAD "[31mc" BAD) == 0, "control characters");
    CHECK(strcmp(shown_name("name=a\xC2\x85" "b\xE2\x80\xAE" "c\xE2\x81\xA6" "d\xD8\x9C" "e\xE2\x80\x8F"),
                 "a" BAD "b" BAD "c" BAD "d" BAD "e" BAD) == 0, "C1 controls and direction marks");
    CHECK(strcmp(shown_name("name=a\xFF\xC3"), "a" BAD BAD) == 0, "bytes that are not UTF-8");
    CHECK(strcmp(shown_name("name=\xC0\xAF" "b\xED\xA0\x80" "c\xF4\x90\x80\x80"),
                 BAD BAD "b" BAD BAD BAD "c" BAD BAD BAD BAD) == 0, "overlong forms, surrogates, past U+10FFFF");
    /* 63 bytes hold 31 of these characters of 2 bytes, not 31 and a half */
    char item[256] = "name=";
    for (int i = 0; i < 60; i++) strcat(item, "ü");
    const char *cut = shown_name(item);
    CHECK(strlen(cut) == 62 && strncmp(cut, item + 5, 62) == 0, "a long name is cut between two characters");
    /* the first of two equal keys counts */
    mdns_hub_t hubs[MDNS_FIND_MAX];
    answer_t a;
    answer_start(&a);
    answer_ptr(&a, "Den." SVC);
    answer_srv(&a, "Den." SVC, 8089, "den.local");
    answer_txt(&a, "Den." SVC, TXT("future=1", "", "name=First", "name=Second", "ver=4.2.0"));
    CHECK(parse_answer(&a, hubs) == 1 && strcmp(hubs[0].name, "First") == 0 && strcmp(hubs[0].version, "4.2.0") == 0,
          "unknown and empty strings, and the first of two equal keys");
    answer_start(&a);
    answer_ptr(&a, "Den." SVC);
    answer_srv(&a, "Den." SVC, 8089, "den.local");
    answer_rr(&a, "Den." SVC, 16, "", 0);
    CHECK(parse_answer(&a, hubs) == 1 && !hubs[0].version[0] && !hubs[0].id[0], "a TXT record without a string");
    /* a dot in the instance name (one label) */
    answer_start(&a);
    uint8_t rd[64] = "\x08My.Hub 2";
    answer_rr(&a, SVC, 12, rd, 9 + ref_name(rd + 9, SVC));
    size_t name_at = a.n;
    answer_srv(&a, "xx." SVC, 8089, "den.local");
    /* the SRV name becomes a pointer to the PTR data */
    size_t rd_at = 12 + 24 + 10, tail = a.n - (name_at + 27);
    memmove(a.b + name_at + 2, a.b + name_at + 27, tail);
    ref_u16(a.b + name_at, (uint16_t)(0xC000 | rd_at));
    a.n = name_at + 2 + tail;
    CHECK(parse_answer(&a, hubs) == 1 && strcmp(hubs[0].name, "My.Hub 2") == 0, "an instance name with a dot");
}

static void test_find_which(void) {
    mdns_hub_t hubs[MDNS_FIND_MAX];
    answer_t a;
    int n = 0;
    /* more Hubs than are kept, one packet each */
    memset(hubs, 0, sizeof(hubs));
    for (int i = 0; i < MDNS_FIND_MAX + 4; i++) {
        char inst[64], id[16];
        snprintf(inst, sizeof(inst), "Hub %d." SVC, i);
        snprintf(id, sizeof(id), "id=%d", i);
        answer_start(&a);
        answer_ptr(&a, inst);
        answer_srv(&a, inst, 8089, "h.local");
        answer_a(&a, "h.local", 192, 168, 1, 100 + i);
        answer_txt(&a, inst, TXT(id));
        n = parse_at_edge(a.b, a.n, SENDER, hubs, n, MDNS_FIND_MAX);
    }
    CHECK(n == MDNS_FIND_MAX && strcmp(hubs[0].name, "Hub 0") == 0 && strcmp(hubs[15].name, "Hub 15") == 0, "at most 16 Hubs, the first ones");
    /* and in one packet, with room for three */
    answer_start(&a);
    for (int i = 0; i < 20; i++) {
        char inst[64];
        snprintf(inst, sizeof(inst), "H%d." SVC, i);
        answer_ptr(&a, inst);
        answer_srv(&a, inst, (uint16_t)(8000 + i), "h.local");
    }
    CHECK(parse_answer(&a, hubs) == MDNS_FIND_MAX, "at most 16 Hubs of one packet");
    CHECK(parse_at_edge(a.b, a.n, SENDER, hubs, 0, 3) == 3, "no more than the room given");
    /* each name reads the whole packet again: no more than 16 of one packet, also when they are no Hubs */
    for (int before = 15; before <= 16; before++) {
        answer_start(&a);
        for (int i = 0; i < before; i++) answer_ptr(&a, "Nobody." SVC);
        answer_ptr(&a, "Den." SVC);
        answer_srv(&a, "Den." SVC, 8089, "den.local");
        CHECK(parse_answer(&a, hubs) == (before == 15), "the first 16 names of a packet count");
    }

    /* the same id is the same Hub, whatever its name; "unknown" (no unit id) names none */
    answer_start(&a);
    answer_ptr(&a, "A." SVC);
    answer_srv(&a, "A." SVC, 8089, "a.local");
    answer_txt(&a, "A." SVC, TXT("id=one"));
    answer_a(&a, "a.local", 192, 168, 1, 31);
    answer_ptr(&a, "B." SVC);
    answer_srv(&a, "B." SVC, 8089, "b.local");
    answer_txt(&a, "B." SVC, TXT("id=one"));
    answer_a(&a, "b.local", 192, 168, 1, 32);
    CHECK(parse_answer(&a, hubs) == 1, "one id, one Hub");
    answer_start(&a);
    answer_ptr(&a, "A." SVC);
    answer_srv(&a, "A." SVC, 8089, "h.local");
    answer_txt(&a, "A." SVC, TXT("id=one"));
    answer_ptr(&a, "B." SVC);
    answer_srv(&a, "B." SVC, 8089, "h.local");
    answer_txt(&a, "B." SVC, TXT("id=two"));
    answer_a(&a, "h.local", 192, 168, 1, 31);
    CHECK(parse_answer(&a, hubs) == 1, "one address and port, one Hub");
    snprintf(test_self.id, sizeof(test_self.id), "unknown");
    answer_start(&a);
    answer_ptr(&a, "A." SVC);
    answer_srv(&a, "A." SVC, 8089, "a.local");
    answer_txt(&a, "A." SVC, TXT("id=unknown"));
    answer_a(&a, "a.local", 192, 168, 1, 31);
    answer_ptr(&a, "B." SVC);
    answer_srv(&a, "B." SVC, 8089, "b.local");
    answer_txt(&a, "B." SVC, TXT("id=unknown"));
    answer_a(&a, "b.local", 192, 168, 1, 32);
    n = parse_answer(&a, hubs);
    CHECK(n == 2, "Hubs without a unit id are told apart by their address, also from this one");
    CHECK(parse_at_edge(a.b, a.n, SENDER, hubs, n, MDNS_FIND_MAX) == 2, "and their second answers are merged");
    test_self.ip[3] = 32;
    CHECK(parse_answer(&a, hubs) == 1 && strcmp(hubs[0].name, "A") == 0, "this Hub without a unit id: left out by its address");
    test_self.port = 9000;
    CHECK(parse_answer(&a, hubs) == 2, "another port of its address is another Hub");
    test_self.port = 8089;
    test_self.ip[3] = 20;
    snprintf(test_self.id, sizeof(test_self.id), "20140101120000-000001");
    /* no address yet (the stubs give none): nothing is sent, and it is no empty result */
    CHECK(hub_mdns_find(hubs, MDNS_FIND_MAX) == MDNS_FIND_FAILED, "a search without a network address fails");
}

int main(void) {
    printf("mdns packet test\n");
    test_find_question();
    test_find_answers();
    test_find_malformed();
    test_find_addresses();
    test_find_wait();
    test_find_texts();
    test_find_which();
    mdns_info_t info;
    memset(&info, 0, sizeof(info));
    snprintf(info.instance, sizeof(info.instance), "Test Hub._harmony-ng._tcp.local");
    snprintf(info.hostname, sizeof(info.hostname), "harmony-ng-20140101120000-000001.local");
    info.port = 8089;
    info.ip[0] = 192; info.ip[1] = 168; info.ip[2] = 1; info.ip[3] = 20;
    info.txt_len = mdns_build_txt(info.txt, sizeof(info.txt), "20140101120000-000001", "2.2.0", 2, 0, 1, "harmony/hub", 0, "Test Hub");

    /* TXT builder */
    const char *txt_expect = "\x18id=20140101120000-000001" "\x09ver=2.2.0" "\x05" "api=2" "\x06" "auth=0" "\x06mqtt=1"
                             "\x11topic=harmony/hub" "\x08legacy=0" "\x0dname=Test Hub";
    CHECK(info.txt_len == strlen(txt_expect) && memcmp(info.txt, txt_expect, info.txt_len) == 0, "TXT rdata (keys in order, topic with mqtt=1)");
    char txt2[MDNS_TXT_MAX];
    size_t n2 = mdns_build_txt(txt2, sizeof(txt2), "x", "1.0.0", 2, 1, 0, "ignored", 0, "N");
    CHECK(memmem(txt2, n2, "topic=", 6) == NULL && memmem(txt2, n2, "\x06" "auth=1", 7) != NULL, "no topic without mqtt; auth=1");

    /* Full response: answer PTR, additionals SRV TXT A. Reference built by hand with the
     * compression pointers the builder must use (every repeated suffix is a pointer). */
    uint8_t ref[1024];
    size_t n = 0;
    n += ref_u16(ref + n, 0); n += ref_u16(ref + n, 0x8400); n += ref_u16(ref + n, 0);
    n += ref_u16(ref + n, 1); n += ref_u16(ref + n, 0); n += ref_u16(ref + n, 3);
    /* PTR: _harmony-ng._tcp.local (offset 12) */
    size_t off_service = n;
    n += ref_name(ref + n, "_harmony-ng._tcp.local");
    n += ref_u16(ref + n, 12); n += ref_u16(ref + n, 0x0001); n += ref_u32(ref + n, 4500);
    /* rdata: "Test Hub" + pointer to the service name */
    n += ref_u16(ref + n, 1 + 8 + 2);
    size_t off_instance = n;
    ref[n++] = 8; memcpy(ref + n, "Test Hub", 8); n += 8;
    n += ref_u16(ref + n, 0xC000 | off_service);
    /* SRV: name = pointer to instance */
    n += ref_u16(ref + n, 0xC000 | off_instance);
    n += ref_u16(ref + n, 33); n += ref_u16(ref + n, 0x8001); n += ref_u32(ref + n, 120);
    /* rdata: 0 0 8089 + hostname: "harmony-ng-20140101120000-000001" + pointer to "local" */
    size_t off_local = off_service + 1 + 11 + 1 + 4; /* after "_harmony-ng" and "_tcp" labels */
    n += ref_u16(ref + n, 6 + 1 + 32 + 2);
    n += ref_u16(ref + n, 0); n += ref_u16(ref + n, 0); n += ref_u16(ref + n, 8089);
    size_t off_host = n;
    ref[n++] = 32; memcpy(ref + n, "harmony-ng-20140101120000-000001", 32); n += 32;
    n += ref_u16(ref + n, 0xC000 | off_local);
    /* TXT */
    n += ref_u16(ref + n, 0xC000 | off_instance);
    n += ref_u16(ref + n, 16); n += ref_u16(ref + n, 0x8001); n += ref_u32(ref + n, 4500);
    n += ref_u16(ref + n, (uint16_t)info.txt_len);
    memcpy(ref + n, info.txt, info.txt_len); n += info.txt_len;
    /* A */
    n += ref_u16(ref + n, 0xC000 | off_host);
    n += ref_u16(ref + n, 1); n += ref_u16(ref + n, 0x8001); n += ref_u32(ref + n, 120);
    n += ref_u16(ref + n, 4);
    ref[n++] = 192; ref[n++] = 168; ref[n++] = 1; ref[n++] = 20;

    uint8_t pkt[1024];
    int len = mdns_build_response(&info, MDNS_R_PTR, MDNS_R_SRV | MDNS_R_TXT | MDNS_R_A, 0, 0, pkt, sizeof(pkt));
    CHECK(len == (int)n, "response length");
    CHECK(len == (int)n && memcmp(pkt, ref, n) == 0, "response bytes (PTR, SRV, TXT, A with compression)");
    if (len != (int)n || memcmp(pkt, ref, n) != 0) {
        printf("    got %d bytes, expected %zu\n", len, n);
        if (len > 0) dump_diff(pkt, ref, (size_t)len < n ? (size_t)len : n);
    }
    CHECK(!hub_ram_class(0) && !hub_ram_class(24575) && !hub_ram_class(32769) &&
          !hub_ram_class(57343) && !hub_ram_class(65537) && !hub_ram_class(UINT32_MAX), "unknown totals");
    CHECK(hub_ram_class(24576) == 32 && hub_ram_class(32768) == 32 &&
          hub_ram_class(57344) == 64 && hub_ram_class(65536) == 64, "inclusive RAM boundaries");
    for (test_ram_mb = 32; test_ram_mb <= 64; test_ram_mb *= 2) {
        mdns_info_t h = info;
        h.txt_len = mdns_build_txt(h.txt, sizeof(h.txt), "20140101120000-000001", "2.2.0", 2, 0, 1, "harmony/hub", 0, "Test Hub");
        CHECK(h.txt_len == info.txt_len + 10 && !memcmp(h.txt, info.txt, info.txt_len) &&
              !memcmp(h.txt + info.txt_len, test_ram_mb == 32 ? "\x09ram_mb=32" : "\x09ram_mb=64", 10),
              "only exact capacity appended");
        int bytes = mdns_build_response(&h, MDNS_R_PTR, MDNS_R_SRV | MDNS_R_TXT | MDNS_R_A, 0, 0, pkt, sizeof(pkt));
        CHECK(bytes == len + 10 && bytes <= MDNS_MAX_PACKET, "bounded response");
        printf("RAM %u: TXT %zu -> %zu/%d, DNS %d -> %d/%d bytes\n", test_ram_mb,
               info.txt_len, h.txt_len, MDNS_TXT_MAX, len, bytes, MDNS_MAX_PACKET);
        CHECK(mdns_build_txt(txt2, h.txt_len - 1, "20140101120000-000001", "2.2.0", 2, 0, 1, "harmony/hub", 0, "Test Hub")
              == info.txt_len && !memcmp(txt2, info.txt, info.txt_len), "tight TXT omits entire hint");
    }
    test_ram_mb = 0;
    /* goodbye: every TTL 0 */
    int glen = mdns_build_response(&info, MDNS_R_ALL, 0, 1, 0, pkt, sizeof(pkt));
    CHECK(glen > 0, "goodbye packet built");
    mdns_query_t parsed;
    CHECK(mdns_parse_query(pkt, (size_t)glen, &parsed) == 0 && parsed.nan == 4, "goodbye parses: 4 answers");
    int all_zero = parsed.nan == 4;
    for (int i = 0; i < parsed.nan; i++) if (parsed.an[i].ttl != 0) all_zero = 0;
    CHECK(all_zero, "goodbye TTLs are 0");
    /* legacy unicast: the id is echoed */
    len = mdns_build_response(&info, MDNS_R_A, 0, 0, 0xBEEF, pkt, sizeof(pkt));
    CHECK(len > 0 && pkt[0] == 0xBE && pkt[1] == 0xEF, "query id echoed");
    /* enumeration */
    len = mdns_build_response(&info, MDNS_R_ENUM, 0, 0, 0, pkt, sizeof(pkt));
    CHECK(mdns_parse_query(pkt, (size_t)len, &parsed) == 0 && parsed.nan == 1 && parsed.an[0].type == 12 &&
          mdns_name_eq(parsed.an[0].name, MDNS_ENUM_SERVICE) && mdns_name_eq(parsed.an[0].rdname, MDNS_SERVICE),
          "enumeration PTR");
    /* too small a buffer */
    CHECK(mdns_build_response(&info, MDNS_R_ALL, 0, 0, 0, pkt, 40) == -1, "small buffer refused");

    /* Probe: 2 QU ANY questions, 2 authority records */
    len = mdns_build_probe(&info, pkt, sizeof(pkt));
    CHECK(len > 0 && mdns_parse_query(pkt, (size_t)len, &parsed) == 0, "probe parses");
    CHECK(parsed.nq == 2 && parsed.q[0].type == 255 && parsed.q[0].unicast && mdns_name_eq(parsed.q[0].name, info.instance)
          && mdns_name_eq(parsed.q[1].name, info.hostname), "probe questions: instance and hostname, ANY, QU");
    CHECK(len > 0 && pkt[8] == 0 && pkt[9] == 2, "probe has 2 authority records");

    /* Query parser: a PTR question with QU and a known answer whose rdata is a compressed name */
    uint8_t q[256];
    size_t m = 0;
    m += ref_u16(q + m, 0x1234); m += ref_u16(q + m, 0); m += ref_u16(q + m, 1); m += ref_u16(q + m, 1);
    m += ref_u16(q + m, 0); m += ref_u16(q + m, 0);
    size_t qoff = m;
    m += ref_name(q + m, "_harmony-ng._tcp.local");
    m += ref_u16(q + m, 12); m += ref_u16(q + m, 0x8001);
    m += ref_u16(q + m, 0xC000 | qoff); /* answer name: pointer */
    m += ref_u16(q + m, 12); m += ref_u16(q + m, 1); m += ref_u32(q + m, 3000);
    m += ref_u16(q + m, 1 + 8 + 2);
    q[m++] = 8; memcpy(q + m, "Test Hub", 8); m += 8;
    m += ref_u16(q + m, 0xC000 | qoff);
    CHECK(mdns_parse_query(q, m, &parsed) == 0, "query parses");
    CHECK(parsed.id == 0x1234 && parsed.nq == 1 && parsed.q[0].type == 12 && parsed.q[0].unicast &&
          mdns_name_eq(parsed.q[0].name, "_harmony-ng._tcp.local"), "question fields");
    CHECK(parsed.nan == 1 && parsed.an[0].ttl == 3000 && mdns_name_eq(parsed.an[0].rdname, "Test Hub._harmony-ng._tcp.local"),
          "known answer with compressed rdata");
    /* Home Assistant's search: our service among many others, and our known answer after others */
    uint8_t many[2048];
    m = ref_u16(many, 0); m += ref_u16(many + m, 0); m += ref_u16(many + m, 30); m += ref_u16(many + m, 10);
    m += ref_u16(many + m, 0); m += ref_u16(many + m, 0);
    for (int i = 1; i <= 30; i++) {
        char type[40];
        snprintf(type, sizeof(type), "_other-%d._tcp.local", i);
        m += ref_name(many + m, i == 20 ? "_harmony-ng._tcp.local" : i == 30 ? "_services._dns-sd._udp.local" : type);
        m += ref_u16(many + m, 12); m += ref_u16(many + m, 1);
    }
    for (int i = 1; i <= 10; i++) {
        const char *type = i == 10 ? "_harmony-ng._tcp.local" : "_other-1._tcp.local";
        uint8_t inst[64];
        size_t il = ref_name(inst, i == 10 ? "Test Hub._harmony-ng._tcp.local" : "x._other-1._tcp.local");
        m += ref_name(many + m, type);
        m += ref_u16(many + m, 12); m += ref_u16(many + m, 1); m += ref_u32(many + m, 4500);
        m += ref_u16(many + m, (unsigned)il);
        memcpy(many + m, inst, il); m += il;
    }
    CHECK(mdns_parse_query(many, m, &parsed) == 0 && parsed.nq == 2 && mdns_name_eq(parsed.q[0].name, "_harmony-ng._tcp.local") &&
          mdns_name_eq(parsed.q[1].name, "_services._dns-sd._udp.local"), "our questions found among 30");
    CHECK(parsed.nan == 1 && mdns_name_eq(parsed.an[0].rdname, "Test Hub._harmony-ng._tcp.local"), "our known answer found among 10");
    /* truncated and looping packets are refused */
    CHECK(mdns_parse_query(q, 20, &parsed) == -1, "truncated query refused");
    uint8_t loop[16] = { 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0xC0, 12, 0, 12 };
    CHECK(mdns_parse_query(loop, sizeof(loop), &parsed) == -1, "pointer loop refused");
    CHECK(mdns_name_eq("Test Hub._HARMONY-NG._tcp.local", "test hub._harmony-ng._tcp.local"), "case-insensitive names");

    /* mdns_make_info: unsafe characters, fallback IP, suffix after a conflict */
    struct hub_settings st;
    memset(&st, 0, sizeof(st));
    snprintf(st.hub_name, sizeof(st.hub_name), "  Living/Room: Hub #1 ");
    mdns_info_t mi;
    mdns_make_info(&mi, &st, NULL);
    CHECK(strcmp(mi.instance, "Living-Room- Hub -1._harmony-ng._tcp.local") == 0, mi.instance);
    CHECK(strcmp(mi.hostname, "harmony-ng-20140101120000-000001.local") == 0, "hostname from the hub id");
    CHECK(mi.ip[0] == 127 && mi.ip[3] == 1, "loopback fallback without an interface address");
    mdns_make_info(&mi, &st, "20140101120000-000001");
    CHECK(strcmp(mi.instance, "Living-Room- Hub -1 20140101120000-000001._harmony-ng._tcp.local") == 0, "instance with the conflict suffix");
    st.hub_name[0] = '\0';
    mdns_make_info(&mi, &st, NULL);
    CHECK(strcmp(mi.instance, "Harmony Hub._harmony-ng._tcp.local") == 0, "default name");

    /* a long name with the conflict suffix: the instance label stays within 63 bytes (the suffix
     * is kept, the name shortened) and the probe and the response can still be built */
    snprintf(st.hub_name, sizeof(st.hub_name), "%s", "Living Room Harmony Hub next to the big TV in the corner xx");
    mdns_make_info(&mi, &st, NULL);
    CHECK(mdns_build_probe(&mi, pkt, sizeof(pkt)) > 0, "long name without a suffix: probe built");
    mdns_make_info(&mi, &st, "20140101120000-000001");
    const char *dot = strchr(mi.instance, '.');
    size_t label = dot ? (size_t)(dot - mi.instance) : strlen(mi.instance);
    CHECK(label <= 63, "long name with the suffix: instance label at most 63 bytes");
    CHECK(strstr(mi.instance, " 20140101120000-000001._harmony-ng._tcp.local") != NULL, "the suffix and the service are kept");
    CHECK(strncmp(mi.instance, "Living Room Harmony Hub", 23) == 0, "the name is shortened, not replaced");
    CHECK(mdns_build_probe(&mi, pkt, sizeof(pkt)) > 0, "long name with the suffix: probe built");
    CHECK(mdns_build_response(&mi, MDNS_R_ALL | MDNS_R_ENUM, 0, 0, 0, pkt, sizeof(pkt)) > 0,
          "long name with the suffix: announcement built");
    snprintf(st.hub_name, sizeof(st.hub_name), "%s", "A name that is exactly forty-one bytes xx");
    mdns_make_info(&mi, &st, "20140101120000-000001");
    CHECK(strcmp(mi.instance, "A name that is exactly forty-one bytes xx 20140101120000-000001._harmony-ng._tcp.local") == 0,
          "a name that fits is not changed");

    if (g_failures) {
        printf("%d check(s) FAILED\n", g_failures);
        return 1;
    }
    printf("All mdns packet checks passed\n");
    return 0;
}
