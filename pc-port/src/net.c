// Battle against a friend over the network. The game's own two-player battle runs in step on both sides: in each step both get the same two packets of 28 bytes
// (buttons, touch, small messages), one from each player. Here these packets travel by UDP in place of the DS's wireless; a step waits until the friend's packet is there.
// The lobby (below) brings two players with the same PIN together: on the same Wi-Fi by a call to everybody, over the internet through public MQTT servers, where both leave their addresses,
// and from then on directly. Only if the routers do not let that through, the packets go on through the MQTT servers, slower.
// Such free servers are busy or away at times, so all of MEET are used at once and whatever comes first counts.
#include "hw.h"
#include "net.h"
#include <time.h>
#include <errno.h>
#include <pthread.h>
#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#include <mswsock.h>
#define NONBLOCK(s) ioctlsocket(s, FIONBIO, &(u_long){1})
#define CLOSE closesocket
#define NOSIGNAL 0
BOOLEAN NTAPI SystemFunction036(PVOID, ULONG);
static void chance(void *p, int n) { SystemFunction036(p, n); }
#else
#include <sys/socket.h>
#include <sys/select.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <netdb.h>
#include <fcntl.h>
#include <unistd.h>
#define NONBLOCK(s) fcntl(s, F_SETFL, O_NONBLOCK)
#define CLOSE close
#define NOSIGNAL MSG_NOSIGNAL                                                    // a server that hangs up is no reason to end the program
static void chance(void *p, int n) { FILE *f = fopen("/dev/urandom", "rb"); if (f) { if (fread(p, 1, n, f)) {} fclose(f); } }
#endif
#ifdef PRETEND                                                                  // the simulated phone of a test: servers on this computer
#define MEET "10.0.2.2:21883,10.0.2.2:21884"
#define STUN "10.0.2.2:23478"
#else
#define MEET "broker.hivemq.com:1883,broker.emqx.io:1883,test.mosquitto.org:1883"      // EMQX passes on only 10 messages a second
#define STUN "stun.l.google.com:19302,stun.cloudflare.com:3478"
#endif
typedef struct sockaddr_in Addr;
int net_on, net_delay = 4, net_version; volatile int net_lost;
enum { PACK = 28, KEEP = 64, DATA = 0x4e524247, PUNCH = 0x50524247, NOTE = 0x4c524247, BYE = 0x45524247, PROTOCOL = 2, PORT = 47810 };      // KEEP: packets kept on each side; more than the delay
typedef struct { u32 magic, session, first, count, have; u8 p[KEEP][PACK]; } Gram;   // packets first .. first + count - 1; have = the sender has all of ours before this one
typedef struct { u32 magic, session, hears, time, echo, start, delay, version; } Punch;   // hears: the friend's reach the sender. echo: time of the last one from the friend, plus how long ago that was. start: the battle begins, with this delay and arcade version
static u8 mine[KEEP][PACK], theirs[KEEP][PACK];
static u32 made, got, acked, begin, session;                                     // own packets made, theirs received, own ones the friend has; step at which the battle began
static int sock = -1, relay; static Addr peer; static double heard, sent;        // relay: through the MQTT server
static double now(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec + t.tv_nsec / 1e9; }
static int from_relay(void *p, int max); static void to_relay(const void *p, int n);

static void deliver(const void *p, int n) { if (relay) to_relay(p, n); else sendto(sock, p, n, 0, (struct sockaddr *)&peer, sizeof peer); }
static void post(void) {
    Gram g = {DATA, session, acked, made - acked, got};
    for (u32 i = 0; i < g.count; i++) memcpy(g.p[i], mine[(acked + i) % KEEP], PACK);
    deliver(&g, offsetof(Gram, p) + g.count * PACK); sent = now();
}
static void take(const Gram *g, int n) {
    if (n < 8 || g->session != session) return;                                  // only the right session counts, wherever it comes from
    if (g->magic == BYE) net_lost = 1;
    if (g->magic == PUNCH && net_on == 2) deliver(&(Punch){PUNCH, session, 1, 0, 0, 1}, sizeof(Punch));      // the friend, who opened the room, may not know yet that this side has begun. Only one side answers, or the two would answer each other for ever
    if (g->magic != DATA || n < (int)offsetof(Gram, p) || g->count > KEEP || n != (int)(offsetof(Gram, p) + g->count * PACK)) return;
    heard = now(); if (g->have - acked <= made - acked) acked = g->have;
    for (u32 i = 0; i < g->count; i++) if (g->first + i == got && (s32)(got - made + net_delay) < KEEP) memcpy(theirs[got++ % KEEP], g->p[i], PACK);
}
void net_poll(void) {
    static Gram g; int n; if (sock < 0) return;
    while ((n = recvfrom(sock, (char *)&g, sizeof g, 0, 0, 0)) > 0) take(&g, n);
    if (relay) while ((n = from_relay(&g, sizeof g)) > 0) take(&g, n);
    if (now() - sent > (relay ? .045 : .015)) post();
    if (now() - heard > 15) net_lost = 1;
}
void net_bye(void) { if (net_on) for (int i = 0; i < 5; i++) deliver(&(u32[]){BYE, session}, 8); }

// ---- the game's side ----
#define WH rd32(C, 0x20a44e0)                                                    // the game's wireless state: +0x64 what it does (7 = shares data, opened the room, 10 = shares data, joined), +0x72 own number
void net_begin(Cpu *C) { const u32 w = WH; begin = made; wr16(C, w + 0x64, net_on == 1 ? 7 : 10); wr16(C, w + 0x66, net_on == 1 ? 7 : 10); wr16(C, w + 0x6c, 0); wr16(C, w + 0x72, net_on - 1); wr16(C, w + 0x74, rd16(C, w + 0x74) | 0x40); }
int net_hook(Cpu *C) {
    u32 *r = C->r;
    switch (C->pc) {
    case 0x2031108: {                                                            // may the game take a step? 5 = not yet
        net_poll(); const u32 need = made - begin < (u32)net_delay ? 0 : made - net_delay + 1;
        r[0] = (need && (s32)(got - need) < 0) || made - acked >= KEEP - 1 ? 5 : 0; break; }
    case 0x20310ac:                                                              // own packet
        for (int i = 0; i < PACK; i++) mine[made % KEEP][i] = rd8(C, r[1] + i);
        made++; if (!relay) post();
        if (verbose && made % 60 == 0) { extern u32 fight; u32 h = 0; if (fight) for (int i = 0x24c; i < 0x43c; i += 4) h = h * 31 + rd32(C, fight + i); LOG("step %u: chance %08x %08x players %08x flags %08x (frame %u)\n", made, fight ? rd32(C, fight + 0x148) : 0, fight ? rd32(C, fight + 0x14c) : 0, h, fight ? rd32(C, fight + 0x4c0) : 0, frame); }
        break;
    case 0x20310c0: {                                                            // packet of player r1 for this step, or 0
        const u32 k = made - 1 - net_delay, to = 0x20a4780 + r[1] * PACK; if (r[1] > 1 || made - 1 - begin < (u32)net_delay) { r[0] = 0; break; }
        const u8 *p = (int)r[1] == net_on - 1 ? mine[k % KEEP] : theirs[k % KEEP]; for (int i = 0; i < PACK; i++) wr8(C, to + i, p[i]); r[0] = to; break; }
    case 0x2032340: net_poll(); break;                                           // the wireless hardware's step, once a frame
    case 0x204f924: { const u32 w = WH; wr16(C, w + 0x64, 0); wr16(C, w + 0x66, 0); wr16(C, w + 0x74, rd16(C, w + 0x74) & ~0x40); r[0] = 1; break; }   // disconnect: the friend stays for the next battle
    default: return 0;
    }
    C->pc = r[14]; return 1;
}

// ---- scrambling, so that others who listen at the public server see neither PIN nor addresses. A six-digit PIN is no real secret: anyone who tries them all can read along ----
static u8 key[32];
static void mix(u32 s[16]) {                                                     // the ChaCha20 permutation
#define Q(a, b, c, d) s[a] += s[b], s[d] = (s[d] ^ s[a]) << 16 | (s[d] ^ s[a]) >> 16, s[c] += s[d], s[b] = (s[b] ^ s[c]) << 12 | (s[b] ^ s[c]) >> 20, s[a] += s[b], s[d] = (s[d] ^ s[a]) << 8 | (s[d] ^ s[a]) >> 24, s[c] += s[d], s[b] = (s[b] ^ s[c]) << 7 | (s[b] ^ s[c]) >> 25
    for (int i = 0; i < 10; i++) { Q(0, 4, 8, 12); Q(1, 5, 9, 13); Q(2, 6, 10, 14); Q(3, 7, 11, 15); Q(0, 5, 10, 15); Q(1, 6, 11, 12); Q(2, 7, 8, 13); Q(3, 4, 9, 14); }
}
static void hash(u8 out[32], const void *a, int na, const void *b, int nb) {     // a sponge: 32 bytes in, mix, ...
    u32 s[16] = {0x61707865, 0x3320646e, 0x79622d32, 0x6b206574, na, nb}; u8 *x = (u8 *)(s + 8); int k = 0;
    for (int i = 0; i < na + nb; i++) { x[k++] ^= i < na ? ((const u8 *)a)[i] : ((const u8 *)b)[i - na]; if (k == 32) mix(s), k = 0; }
    x[k] ^= 0x80; mix(s); mix(s); memcpy(out, x, 32);
}
static void stream(const u8 *nonce, u8 *p, int n) { u8 h[32], m[12]; memcpy(m, nonce, 8); for (int i = 0; i < n; i++) { if (i % 32 == 0) memcpy(m + 8, &i, 4), hash(h, key, 32, m, 12); p[i] ^= h[i % 32]; } }
typedef struct { u32 version, kind, from, to; struct { u32 ip, port; } a[4]; } Note;      // kind: 1 = from the one who opened the room, 2 = wants to join. from, to: a number each side makes up for itself
typedef struct { u32 magic; u8 nonce[8], tag[8]; Note n; } Sealed;
static Sealed seal(Note n) { Sealed s = {NOTE}; u8 h[32]; chance(s.nonce, 8); stream(s.nonce, (u8 *)&n, sizeof n); s.n = n; hash(h, key, 32, s.nonce, 16 + sizeof n); memcpy(s.tag, h, 8); return s; }
static int unseal(Sealed s, int n, Note *o) { u8 h[32], t[8]; if (n != sizeof s || s.magic != NOTE) return 0; memcpy(t, s.tag, 8); memset(s.tag, 0, 8); hash(h, key, 32, s.nonce, 16 + sizeof *o); if (memcmp(h, t, 8)) return 0; *o = s.n; stream(s.nonce, (u8 *)o, sizeof *o); return 1; }

// ---- the public servers: MQTT 3.1.1, only what is needed ----
typedef struct { int s, state, n; double since, last; u8 in[4096]; } Meet;             // state: 1 = connecting, 2 = has asked for the friend's messages, 3 = gets them. since: the last change or sign of life sent
static Meet meet[3]; static char inbox[40], outbox[40];
static Addr place[5]; static char name[5][80]; static volatile int known[5], asking; static int nmeet, nname;      // the MQTT servers, then the STUN servers
static int where(const char *text, Addr *a) {                                    // "host:port"
    char h[80]; int p; if (!text || sscanf(text, "%79[^:]:%d", h, &p) != 2) return 0;
    struct addrinfo hint = {.ai_family = AF_INET, .ai_socktype = SOCK_STREAM}, *r; if (getaddrinfo(h, 0, &hint, &r)) return 0;
    *a = *(Addr *)r->ai_addr; a->sin_port = htons(p); freeaddrinfo(r); return 1;
}
static void *ask_names(void *x) { for (int i = 0; i < nname; i++) if (!known[i]) known[i] = where(name[i], &place[i]); asking = 0; return 0; }      // on its own thread: without internet this can take long
static void drop(Meet *m) { if (m->state) CLOSE(m->s); m->state = m->n = 0; m->since = now(); }
static void mq(Meet *m, u8 type, const void *a, int na, const void *b, int nb) {
    u8 t[2300]; int k = 1, n = na + nb; if (n > 2200) return; t[0] = type; do { t[k++] = (n & 127) | (n > 127) << 7; } while (n >>= 7);
    memcpy(t + k, a, na); memcpy(t + k + na, b, nb); k += na + nb; if (send(m->s, (char *)t, k, NOSIGNAL) != k) drop(m);
}
static void to_relay(const void *p, int n) { u8 t[42] = {0, (u8)strlen(outbox)}; memcpy(t + 2, outbox, t[1]); for (int i = 0; i < nmeet; i++) if (meet[i].state == 3 && now() - meet[i].last > (i ? .105 : .04)) meet[i].last = now(), mq(&meet[i], 0x30, t, 2 + t[1], p, n); }
static void tend(Meet *m, const Addr *a) {                                       // connects, asks for the messages, stays connected
    const double t = now(); if (m->state && m->state < 3 && t - m->since > 15) drop(m);
    if (!m->state) { if (m->since && t - m->since < 5) return; m->s = socket(AF_INET, SOCK_STREAM, 0); NONBLOCK(m->s); connect(m->s, (struct sockaddr *)a, sizeof *a); m->state = 1; m->n = 0; m->since = t; return; }
    if (m->state == 3 && t - m->since > 25) m->since = t, mq(m, 0xc0, 0, 0, 0, 0);
    if (m->state != 1) return;
    fd_set w, x; FD_ZERO(&w); FD_ZERO(&x); FD_SET(m->s, &w); FD_SET(m->s, &x); if (select(m->s + 1, 0, &w, &x, &(struct timeval){0, 0}) < 1) return;
    int bad = 0; socklen_t len = sizeof bad; getsockopt(m->s, SOL_SOCKET, SO_ERROR, (char *)&bad, &len); if (bad || FD_ISSET(m->s, &x)) { drop(m); return; }
    setsockopt(m->s, IPPROTO_TCP, 1 /* TCP_NODELAY */, (char *)&(int){1}, sizeof(int)); m->state = 2;
    u8 id[8], c[34] = {0, 4, 'M', 'Q', 'T', 'T', 4, 2, 0, 60, 0, 20, 'g', 'b', 'r', '-'}; chance(id, 8); for (int i = 0; i < 16; i++) c[16 + i] = "0123456789abcdef"[id[i / 2] >> i % 2 * 4 & 15]; mq(m, 0x10, c, 32, 0, 0);
    u8 s[48] = {0, 1, 0, (u8)strlen(inbox)}; memcpy(s + 4, inbox, s[3]); if (m->state) mq(m, 0x82, s, 5 + s[3], 0, 0);
}
static int heard_from(Meet *m, void *p, int max) {                               // the next message, 0 = none
    while (m->state > 1) {
        int n = 0, h = 1, whole = 0; while (h < 5 && h < m->n && !whole) n |= (m->in[h] & 127) << 7 * (h - 1), whole = !(m->in[h++] & 128);
        if ((!whole && h == 5) || n > (int)sizeof m->in - 8) { drop(m); break; }
        if (whole && m->n >= h + n) {
            const u8 *b = m->in + h; const int type = m->in[0] >> 4, t = n >= 2 ? b[0] << 8 | b[1] : 0, k = type == 3 && n >= 2 + t && n - 2 - t <= max ? n - 2 - t : 0; const int no = (type == 2 && n > 1 && b[1]) || (type == 9 && n > 2 && b[2] > 2);
            if (type == 9) { LOG("meeting server %d ready after %.1f s\n", (int)(m - meet), now() - m->since); m->state = 3; m->since = now(); }
            if (k) memcpy(p, b + 2 + t, k);
            memmove(m->in, m->in + h + n, m->n -= h + n); if (no) drop(m); if (k) return k;
            continue;
        }
        const int k = recv(m->s, (char *)m->in + m->n, sizeof m->in - m->n, 0); if (k > 0) { m->n += k; continue; }
#ifdef _WIN32
        if (!k || WSAGetLastError() != WSAEWOULDBLOCK) drop(m);
#else
        if (!k || (errno != EAGAIN && errno != EWOULDBLOCK)) drop(m);
#endif
        break;
    }
    return 0;
}
static int from_relay(void *p, int max) { for (int i = 0, k; i < nmeet; i++) if (known[i]) { tend(&meet[i], &place[i]); if ((k = heard_from(&meet[i], p, max))) return k; } return 0; }

// ---- the lobby. tell: "pin 123456", "wait" the room can be found, "lan" no internet, only on the same Wi-Fi, "search", "none" no such room so far, "found" a friend, "slow" the way is too slow so far, "old" the two programs do not fit together, "play direct 30" / "play relay 200" connected, with the milliseconds there and back ----
static void ask_stun(void) { u8 q[20] = {0, 1, 0, 0, 0x21, 0x12, 0xa4, 0x42}; chance(q + 8, 12); for (int i = nmeet; i < nname; i++) if (known[i]) sendto(sock, (char *)q, 20, 0, (struct sockaddr *)&place[i], sizeof *place); }
static int seen_from(const u8 *b, int n, Addr *a) {                              // a STUN server's answer: how the outside sees this socket
    if (n < 20 || b[0] != 1 || b[1] != 1 || b[4] != 0x21 || b[5] != 0x12 || b[6] != 0xa4 || b[7] != 0x42) return 0;
    for (int i = 20; i + 12 <= n; i += 4 + (((b[i + 2] << 8 | b[i + 3]) + 3) & ~3)) if (!b[i] && b[i + 1] == 0x20 && b[i + 5] == 1) { u8 v[6]; for (int k = 0; k < 6; k++) v[k] = b[i + 6 + k] ^ "\x21\x12\x21\x12\xa4\x42"[k]; memcpy(&a->sin_port, v, 2); memcpy(&a->sin_addr, v + 2, 4); return 1; }
    return 0;
}
static int start(int side, int port) {
#ifdef _WIN32
    WSADATA w; WSAStartup(0x202, &w);
#endif
    Addr a = {.sin_family = AF_INET}; const int here = getenv("NETHERE") != 0; a.sin_addr.s_addr = here ? inet_addr("127.0.0.1") : 0; sock = socket(AF_INET, SOCK_DGRAM, 0);
    a.sin_port = htons(port); if (bind(sock, (struct sockaddr *)&a, sizeof a)) { a.sin_port = 0; if (bind(sock, (struct sockaddr *)&a, sizeof a)) return 0; }
    NONBLOCK(sock); setsockopt(sock, SOL_SOCKET, SO_BROADCAST, (char *)&(int){1}, sizeof(int));
#ifdef _WIN32
    DWORD k; WSAIoctl(sock, SIO_UDP_CONNRESET, &(BOOL){0}, sizeof(BOOL), 0, 0, &k, 0, 0);            // a port that is not open yet is no error
#endif
    return 1;
}
int net_direct(int side, int port, const char *to) { if (!start(side, port) || !where(to, &peer)) return 0; heard = now() + 30; net_on = side; return 1; }

int lobby(int side, char pin[8], void (*tell)(const char *), const volatile int *cancel) {
#ifdef PRETEND
    verbose = 1;
#endif
    u32 me[2]; char s[64]; const char *list[2] = {getenv("NETBROKER") ? getenv("NETBROKER") : MEET, getenv("NETSTUN") ? getenv("NETSTUN") : STUN};
    if (!nname) for (int l = 0; l < 2; l++) { for (const char *q = list[l]; q && *q && nname < (l ? 5 : 3); q = strchr(q, ',') ? strchr(q, ',') + 1 : 0) snprintf(name[nname++], sizeof *name, "%.*s", (int)strcspn(q, ","), q); if (!l) nmeet = nname; }
    
    chance(me, 8); me[0] |= 1; if (side == 1) snprintf(pin, 8, "%06u", me[1] % 1000000);
    hash(key, "GanbaRide room", 14, pin, 6); for (int i = 0; i < 100000; i++) hash(key, key, 32, pin, 6);
    u8 h[32]; hash(h, key, 32, "topic", 5); for (int i = 0; i < 2; i++) { char *b = i ? outbox : inbox; b += snprintf(b, 40, "gbr/"); for (int k = 0; k < 10; k++) b += sprintf(b, "%02x", h[k]); sprintf(b, "/%d", i ? 3 - side : side); }
    if (!start(side, side == 1 ? PORT : 0)) return 0;
    if (side == 1) { snprintf(s, sizeof s, "pin %s", pin); tell(s); } else tell("search");
    Addr self = {.sin_family = AF_INET}, pub = {0}, cand[6]; socklen_t len = sizeof self; getsockname(sock, (struct sockaddr *)&self, &len);
    if (!self.sin_addr.s_addr) { int u = socket(AF_INET, SOCK_DGRAM, 0); Addr out = {.sin_family = AF_INET, .sin_port = htons(9)}, my; out.sin_addr.s_addr = inet_addr("8.8.8.8"); len = sizeof my; if (!connect(u, (struct sockaddr *)&out, sizeof out) && !getsockname(u, (struct sockaddr *)&my, &len)) self.sin_addr = my.sin_addr; CLOSE(u); }      // own address on the Wi-Fi; nothing is sent
    Addr all = {.sin_family = AF_INET, .sin_port = htons(PORT)}; all.sin_addr.s_addr = getenv("NETHERE") ? inet_addr("127.0.0.1") : 0xffffffff; const int apart = getenv("NETFAR") ? atoi(getenv("NETFAR")) : 0;      // for tests on one Wi-Fi: 1 = no call to everybody, 2 = also hide the own address there
    u32 friend_ = 0, echo = 0, ms, tstart = 0; int ncand = 0, direct = 0, viarelay = 0, begun = 0, said = 0, ready = -1, n; double t0 = now(), tnames = -99, tstun = -99, tnote = 0, tpunch = 0, trelay = 0, met = 0, techo = 0, tnewest = 0, firstway = 0; float trip[64]; int ntrip = 0;
    for (; !*cancel;) {
        const double t = now(); ms = (u32)(t * 1000);
        if (!asking && t - tnames > 5) for (int i = 0; i < nname; i++) if (!known[i]) { pthread_t th; asking = 1; tnames = t; if (pthread_create(&th, 0, ask_names, 0)) asking = 0; else pthread_detach(th); break; }
        int any = 0; for (int i = 0; i < nmeet; i++) any |= meet[i].state == 3;
        if (!friend_ && any != ready && (any || t - t0 > 8)) ready = any, tell(!any ? "lan" : side == 1 ? "wait" : "search");
        if (t - tstun > (pub.sin_port ? 15 : 1)) tstun = t, ask_stun();
        static union { Gram g; Sealed s; Punch p; u8 b[1]; } x; Addr from; int way = 1;                           // way: 1 = UDP, 2 = the server
        for (;;) {
            if (way == 1) { len = sizeof from; if ((n = recvfrom(sock, (char *)&x, sizeof x, 0, (struct sockaddr *)&from, &len)) <= 0) way = 2; }
            if (way == 2 && (n = from_relay(&x, sizeof x)) <= 0) break;
            if (way == 1 && seen_from(x.b, n, &pub)) { LOG("outside address known (port %s)\n", pub.sin_port == self.sin_port ? "the same" : "another"); continue; }
            Note k; if (unseal(x.s, n, &k)) {
                if (k.version != PROTOCOL) { if (said != 9) tell("old"), said = 9; continue; }
                if (k.kind != 3 - (u32)side || (side == 2 && k.to != me[0]) || !k.from) continue;
                if (friend_ && friend_ != k.from && t - techo < 5) continue;                                     // the room is full
                if (friend_ != k.from) { friend_ = k.from; met = t; echo = 0; ncand = direct = viarelay = ntrip = 0; techo = t; firstway = 0; u32 two[2] = {side == 1 ? me[0] : friend_, side == 1 ? friend_ : me[0]}; hash(h, key, 32, two, 8); memcpy(&session, h, 4); tell("found"); }
                ncand = 0; for (int i = 0; i < 4; i++) if (k.a[i].port && k.a[i].port < 65536) cand[ncand] = (Addr){.sin_family = AF_INET, .sin_port = htons(k.a[i].port)}, cand[ncand++].sin_addr.s_addr = k.a[i].ip;
                if (way == 1) cand[ncand++] = from;
                if (side == 1) tnote = 0;
            } else if (friend_ && n == sizeof(Punch) && x.p.magic == PUNCH && x.p.session == session) {
                if (way == 1 && getenv("NETRELAY")) continue;                                   // to try the slow way
                techo = t; if ((way == 1 || !direct) && (!echo || (s32)(x.p.time - echo) > 0)) echo = x.p.time, tnewest = t; const float r = x.p.echo ? (float)(s32)(ms - x.p.echo) : -1;
                if (way == 1 && x.p.hears) { if (!direct) peer = from, ntrip = 0, firstway = t; direct = 1; }
                if (way == 2 && x.p.hears) viarelay = 1;
                if (r >= 0 && (way == 1 || !direct) && r < 5000) trip[ntrip++ % 32] = r;
                if (way == 1 && ncand < 6) { int i = 0; while (i < ncand && (cand[i].sin_addr.s_addr != from.sin_addr.s_addr || cand[i].sin_port != from.sin_port)) i++; if (i == ncand) cand[ncand++] = from; }      // a router may show the friend at another address than the one it told
                if (x.p.start) { if (side == 2) net_delay = x.p.delay < 2 ? 2 : x.p.delay > 40 ? 40 : x.p.delay, net_version = x.p.version % 9, relay = x.p.start == 2; begun = 1; }
            }
        }
        if (begun) break;
        if (!friend_ || side == 1 ? tnote == 0 || (side == 2 && t - tnote > .7) : t - tnote > 2) {                // calls for the room, or the answer
            if (side == 2 || friend_) {
                Note k = {PROTOCOL, side, me[0], friend_}; if (apart < 2) k.a[0].ip = self.sin_addr.s_addr, k.a[0].port = ntohs(self.sin_port); if (pub.sin_port) k.a[1].ip = pub.sin_addr.s_addr, k.a[1].port = ntohs(pub.sin_port);
                Sealed o = seal(k); to_relay(&o, sizeof o); if (side == 2 && !apart) sendto(sock, (char *)&o, sizeof o, 0, (struct sockaddr *)&all, sizeof all); else for (int i = 0; i < ncand; i++) sendto(sock, (char *)&o, sizeof o, 0, (struct sockaddr *)&cand[i], sizeof *cand);
            }
            tnote = t;
        }
        if (side == 2 && !friend_ && t - t0 > 12 && !said) said = 1, tell("none");
        if (friend_ && t - tpunch > .05) {
            if (side == 1 && !tstart && (direct ? t - firstway > .8 && ntrip > 7 : viarelay && t - met > 7 && ntrip > 5)) {      // enough is known: begin. shortcut: the delay stays the same for the whole evening, however the connection changes
                relay = !direct; if (ntrip > 32) ntrip = 32; for (int i = 1; i < ntrip; i++) for (int j = i; j && trip[j] < trip[j - 1]; j--) { const float q = trip[j]; trip[j] = trip[j - 1]; trip[j - 1] = q; }
                net_delay = (int)((trip[ntrip * 9 / 10] / 2 + (relay ? 100 : 20)) / 33.4f) + 1; if (net_delay < 2) net_delay = 2;       // a step is two frames; the packets are looked at once a frame
                net_version = me[1] / 1000000 % 9;
                if (net_delay > 14) { ntrip = 0; if (said != 8) tell("slow"), said = 8; } else tstart = relay ? 2 : 1;      // half a second between button and effect is no game: goes on trying
            }
            Punch p = {PUNCH, session, echo && t - techo < 2, ms | !ms, echo ? echo + (u32)((t - tnewest) * 1000) : 0, tstart, net_delay, net_version};
            if (direct) sendto(sock, (char *)&p, sizeof p, 0, (struct sockaddr *)&peer, sizeof peer); else for (int i = 0; i < ncand; i++) sendto(sock, (char *)&p, sizeof p, 0, (struct sockaddr *)&cand[i], sizeof *cand);
            if (!direct && t - met > 4 && t - trelay > .25) to_relay(&p, sizeof p), trelay = t;
            tpunch = t;
        }
        if (friend_ && t - techo > 12) friend_ = 0, tstart = 0, said = 0, ready = -1, t0 = t;      // gone again
        nanosleep(&(struct timespec){0, 5000000}, 0);
    }
    if (*cancel || !relay) for (int i = 0; i < 3; i++) drop(&meet[i]), meet[i].since = 0;
    if (*cancel) { CLOSE(sock); sock = -1; return 0; }
    if (side == 2) deliver(&(Punch){PUNCH, session, 1, 0, 0, 1}, sizeof(Punch));
    if (ntrip > 32) ntrip = 32;
    LOG("delay %d steps, 9 of 10 trips there and back within %.0f ms\n", net_delay, ntrip ? trip[ntrip * 9 / 10] : 0);
    heard = now() + 20; net_on = side;
    snprintf(s, sizeof s, "play %s %d", relay ? "relay" : "direct", ntrip ? (int)trip[ntrip / 2] : 0); tell(s); return 1;
}
