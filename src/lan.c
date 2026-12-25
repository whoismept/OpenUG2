#if !defined(_WIN32) && !defined(_DEFAULT_SOURCE)
#define _DEFAULT_SOURCE
#endif
#if defined(__APPLE__) && !defined(_DARWIN_C_SOURCE)
#define _DARWIN_C_SOURCE
#endif
#include "lan.h"
#include <float.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
typedef int LanSocklen;
typedef SOCKET LanSocket;
#define LAN_BAD_SOCKET INVALID_SOCKET
#define close closesocket
#else
#include <arpa/inet.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>
typedef int LanSocket;
typedef socklen_t LanSocklen;
#define LAN_BAD_SOCKET (-1)
#endif

#define MAGIC 0x3247554fu           /* "OUG2" */
#define VERSION LAN_PROTOCOL
#define PACKET LAN_PACKET
typedef char lan_float_format[sizeof(float)==4 && FLT_RADIX==2 && FLT_MANT_DIG==24 && FLT_MAX_EXP==128?1:-1];
typedef char lan_snapshot_fits[24+45+LAN_PLAYERS*(37+51)<=PACKET?1:-1];
#define TIMEOUT 5.0                 /* seconds without a word before a player is gone */
#define LOADING_TIMEOUT 60.0     /* Course preparation can block before loading is announced. */
#define COUNTDOWN 5.0
enum { MSG_ASK = 1, MSG_GAME, MSG_ME, MSG_ALL, MSG_NO, MSG_BYE };
typedef struct { unsigned char addr[4]; uint16_t port; } Peer;
struct Lan {
    LanSocket sock; int state, why, slot, host;
    uint32_t sequence, seen[LAN_PLAYERS], retired[64]; unsigned retired_count;
    double budget_at, answer_at; unsigned budget, answers;
#ifdef LAN_TEST
    unsigned char sent[PACKET]; size_t sent_len; uint16_t sent_port;
#endif
    uint16_t port, ask_port;
    unsigned char ask[4];           /* an address given by the player; 0 = none */
    uint32_t id, key[LAN_PLAYERS];  /* the game; each player's own secret, known to the host */
    Peer peer[LAN_PLAYERS];
    double heard[LAN_PLAYERS], last_sent, last_ask, go_at, started, now;
    LanPlayer player[LAN_PLAYERS];
    LanRace race;
    LanGame game[LAN_FOUND]; int games;
};

/* ---- packets: little-endian, every read checked ---- */
typedef struct { unsigned char *p; size_t n, cap; } Out;
typedef struct { const unsigned char *p; size_t n, at; int bad; } In;
static void put(Out *o, uint32_t v, int bytes) { while (bytes--) { if (o->n < o->cap) o->p[o->n++] = (unsigned char)v; v >>= 8; } }
static void putf(Out *o, float v) { uint32_t u; memcpy(&u, &v, 4); put(o, u, 4); }
static void puts_(Out *o, const char *s, int size) { for (int i = 0, end = 0; i < size; i++) { if (!end && !s[i]) end = 1; put(o, end ? 0 : (unsigned char)s[i], 1); } }
static uint32_t get(In *i, int bytes) {
    uint32_t v = 0;
    if (i->n - i->at < (size_t)bytes) { i->bad = 1; i->at = i->n; return 0; }
    for (int k = 0; k < bytes; k++) v |= (uint32_t)i->p[i->at++] << (8 * k);
    return v;
}
static float getf(In *i, float limit) { uint32_t u = get(i, 4); float v; memcpy(&v, &u, 4); if (!isfinite(v) || fabsf(v) > limit) { i->bad = 1; return 0; } return v; }
static void gets_(In *i, char *s, int size) {
    int end = 0;
    for (int k = 0; k < size; k++) {
        unsigned c = get(i, 1); s[k] = (char)c;
        if ((end && c) || (c && (c < 32 || c > 126))) i->bad = 1;
        if (!c) end = 1;
    }
    if (!end) i->bad = 1;
    s[size - 1] = 0;
}
int lan_local_address(const unsigned char a[4]) {
    return a && (a[0] == 127 || a[0] == 10 || (a[0] == 192 && a[1] == 168) ||
        (a[0] == 172 && a[1] >= 16 && a[1] <= 31) || (a[0] == 169 && a[1] == 254));
}
int lan_address(const char *s, unsigned char a[4]) {
    unsigned v[4]; char tail;
    if (!s || sscanf(s, "%3u.%3u.%3u.%3u%c", v,v+1,v+2,v+3,&tail) != 4) return 0;
    for (int k=0;k<4;k++) if (v[k]>255) return 0;
    unsigned char out[4]; for (int k=0;k<4;k++) out[k]=(unsigned char)v[k];
    if (!lan_local_address(out)) return 0;
    memcpy(a,out,4); return 1;
}
static int valid_race(const LanRace *r) {
    return r && r->event > 0 && r->event <= 65535 && r->laps >= 1 && r->laps <= 10 &&
        !r->reverse && !r->traffic && !r->opponents && r->grid_ready<=1;
}
static void put_pose(Out *o, const LanPose *p) {
    put(o, p->tick, 4);
    for (int k = 0; k < 3; k++) putf(o, p->pos[k]);
    putf(o, p->heading); putf(o, p->pitch); putf(o, p->roll);
    for (int k = 0; k < 3; k++) putf(o, p->vel[k]);
    putf(o, p->steer); putf(o, p->lift); put(o, p->rpm, 2); put(o, p->flags, 1);
}
static void get_pose(In *i, LanPose *p) {
    p->tick = get(i, 4);
    for (int k = 0; k < 3; k++) p->pos[k] = getf(i, 1e5f);
    p->heading = getf(i, 100); p->pitch = getf(i, 10); p->roll = getf(i, 10);
    for (int k = 0; k < 3; k++) p->vel[k] = getf(i, 500);
    p->steer = getf(i, 10); p->lift = getf(i, 10); p->rpm = (uint16_t)get(i, 2); p->flags = (uint8_t)get(i, 1);
    if (p->flags & ~(LAN_BRAKE|LAN_NITROUS|LAN_LIGHTS)) i->bad=1;
    if (p->tick > 60u*60*60*24) i->bad=1;
}
static void put_player(Out *o, const LanPlayer *p) {
    put(o, (uint32_t)(p->present | p->ready << 1 | p->loaded << 2 | p->finished << 3 | p->quit << 4 | p->has_pose << 5), 1);
    puts_(o, p->name, LAN_NAME); puts_(o, p->car, LAN_CAR); put(o, p->finish_tick, 4);
    if (p->has_pose) put_pose(o, &p->pose);
}
static void put_race(Out *o, const LanRace *r) {
    put(o, r->event, 4); put(o, r->seed, 4); put(o, r->laps, 1); put(o, r->reverse, 1); put(o, r->traffic, 1); put(o, r->opponents, 1);
    put(o,r->grid_ready,1);
    for (int k=0;k<2;k++) for (int j=0;j<4;j++) putf(o,r->grid[k][j]);
}
static void get_race(In *i, LanRace *r) {
    r->event = get(i, 4); r->seed = get(i, 4); r->laps = (uint8_t)get(i, 1); r->reverse = (uint8_t)get(i, 1);
    r->traffic = (uint8_t)get(i, 1); r->opponents = (uint8_t)get(i, 1);
    r->grid_ready=(uint8_t)get(i,1);
    for (int k=0;k<2;k++) for (int j=0;j<4;j++) r->grid[k][j]=getf(i,j==3?100:1e5f);
    if (!valid_race(r)) i->bad=1;
}
static void get_player(In *i, LanPlayer *p) {
    uint32_t f = get(i, 1);
    if (f & ~63u) i->bad=1;
    memset(p, 0, sizeof *p);
    p->present = f & 1; p->ready = f >> 1 & 1; p->loaded = f >> 2 & 1; p->finished = f >> 3 & 1; p->quit = f >> 4 & 1; p->has_pose = f >> 5 & 1;
    gets_(i, p->name, LAN_NAME); gets_(i, p->car, LAN_CAR); p->finish_tick = get(i, 4);
    if (p->has_pose) get_pose(i, &p->pose);
    if (p->finish_tick > 60u*60*60*24) i->bad=1;
}
static void begin(Out *o, unsigned char *buffer, int type, uint32_t id) { o->p = buffer; o->n = 0; o->cap = PACKET; put(o, MAGIC, 4); put(o, VERSION, 1); put(o, (uint32_t)type, 1); put(o, id, 4); }

/* ---- socket ---- */
#ifdef LAN_TEST
/* Test builds can replace socket creation and delivery with a datagram queue. */
static int lan_test_no_sockets;
#endif
static int open_socket(Lan *l, uint16_t port) {
#ifdef LAN_TEST
    if (lan_test_no_sockets) {static uint16_t next=30000;l->port=port?port:next++;return 1;}
#endif
    struct sockaddr_in a; LanSocklen n = sizeof a; int on = 1, ttl = 1;
#ifdef _WIN32
    static int up; WSADATA w; if (!up) up = !WSAStartup(MAKEWORD(2, 2), &w);
#endif
    l->sock = socket(AF_INET, SOCK_DGRAM, 0);
    if (l->sock == LAN_BAD_SOCKET) return 0;
    memset(&a, 0, sizeof a); a.sin_family = AF_INET; a.sin_addr.s_addr = htonl(INADDR_ANY); a.sin_port = htons(port);
    setsockopt(l->sock, SOL_SOCKET, SO_BROADCAST, (const char *)&on, sizeof on);
    /* Do not forward even private-address traffic through an IP router. */
    if (setsockopt(l->sock,IPPROTO_IP,IP_TTL,(const char *)&ttl,sizeof ttl)) {close(l->sock);l->sock=LAN_BAD_SOCKET;return 0;}
#ifdef _WIN32
    { u_long yes = 1; if (ioctlsocket(l->sock, FIONBIO, &yes)) {close(l->sock);l->sock=LAN_BAD_SOCKET;return 0;} }
#else
    int flags=fcntl(l->sock,F_GETFL,0);
    if (flags<0 || fcntl(l->sock,F_SETFL,flags|O_NONBLOCK)<0) {close(l->sock);l->sock=LAN_BAD_SOCKET;return 0;}
#endif
    if (bind(l->sock, (struct sockaddr *)&a, sizeof a) || getsockname(l->sock, (struct sockaddr *)&a, &n)) { close(l->sock); l->sock = LAN_BAD_SOCKET; return 0; }
    l->port = ntohs(a.sin_port);
    return 1;
}
static void send_to(Lan *l, const Out *o, const unsigned char addr[4], uint16_t port) {
    struct sockaddr_in a;
    static const unsigned char broadcast[4]={255,255,255,255};
    if (!lan_local_address(addr) && memcmp(addr,broadcast,4)) return;
#ifdef LAN_TEST
    memcpy(l->sent,o->p,o->n); l->sent_len=o->n; l->sent_port=port;
#endif
    if (l->sock == LAN_BAD_SOCKET) return;
    memset(&a, 0, sizeof a); a.sin_family = AF_INET; memcpy(&a.sin_addr, addr, 4); a.sin_port = htons(port);
    (void)!sendto(l->sock, (const char *)o->p, o->n, 0, (struct sockaddr *)&a, sizeof a);     /* a lost packet is replaced by the next */
}
static uint32_t secret(const Lan *l) {
    uint32_t v = 0; FILE *f = fopen("/dev/urandom", "rb");
    if (f) { if (fread(&v, 1, 4, f) != 4) v = 0; fclose(f); }
    if (!v) v = (uint32_t)(uintptr_t)l ^ (uint32_t)rand() * 2654435761u;
    return v ? v : 1;
}

/* ---- game ---- */
static void copy(char *to, const char *from, int size) { snprintf(to, (size_t)size, "%s", from ? from : ""); }
static void stop(Lan *l, int state, int why) {
    if (l->sock != LAN_BAD_SOCKET) close(l->sock);
    l->sock = LAN_BAD_SOCKET; l->state = state; l->why = why; l->slot = -1; l->host = 0; l->games = 0;
    memset(l->player, 0, sizeof l->player);
    memset(l->seen,0,sizeof l->seen); l->sequence=0;
}
Lan *lan_create(void) { Lan *l = calloc(1, sizeof *l); if (l) { l->sock = LAN_BAD_SOCKET; l->slot = -1; } return l; }
void lan_destroy(Lan *l) { if (l) { lan_leave(l); free(l); } }
static void me(Lan *l, int slot, const char *name, const char *car) {
    LanPlayer *p = &l->player[slot];
    memset(p, 0, sizeof *p); p->present = 1; copy(p->name, name, LAN_NAME); copy(p->car, car, LAN_CAR); l->slot = slot;
}
int lan_host(Lan *l, const char *name, const char *car, uint16_t port) {
    if (!l) return 0;
    lan_leave(l);
    if (!open_socket(l, port)) return 0;
    l->retired_count=0;
    l->host = 1; l->state = LAN_LOBBY; l->id = secret(l); l->last_sent = -1; memset(&l->race, 0, sizeof l->race);
    me(l, 0, name, car);
    return 1;
}
int lan_search(Lan *l, uint16_t port) {
    if (!l) return 0;
    lan_leave(l);
    if (!open_socket(l, 0)) return 0;
    l->state = LAN_SEARCHING; l->ask_port = port; memset(l->ask, 0, 4); l->last_ask = -1e9; l->games = 0;
    return 1;
}
void lan_ask(Lan *l, const unsigned char addr[4]) { if (l && l->state == LAN_SEARCHING && lan_local_address(addr)) { memcpy(l->ask, addr, 4); l->last_ask = -1e9; } }
int lan_games(const Lan *l, LanGame *out, int max) {
    int n = l ? l->games : 0;
    if (n > max) n = max;
    if (n > 0) memcpy(out, l->game, (size_t)n * sizeof *out);
    return n;
}
int lan_join(Lan *l, const LanGame *g, const char *name, const char *car) {
    if (!l || !g || !lan_local_address(g->addr) || !valid_race(&g->race) || l->state != LAN_SEARCHING) return 0;
    LanGame wanted = *g;                    /* may point into our own list */
    memset(l->player, 0, sizeof l->player);
    l->id = wanted.id; memcpy(l->peer[0].addr, wanted.addr, 4); l->peer[0].port = wanted.port;
    l->state = LAN_JOINING; l->started = l->heard[0] = l->now; l->last_sent = -1; l->key[0] = secret(l);
    me(l, 1, name, car); l->slot = -1;      /* kept in 1 until the host gives the number */
    return 1;
}
void lan_leave(Lan *l) {
    if (!l) return;
    if (l->sock != LAN_BAD_SOCKET && l->state >= LAN_JOINING && l->state != LAN_LOST) {
        unsigned char b[PACKET]; Out o;
        begin(&o, b, MSG_BYE, l->id); put(&o, l->key[0], 4);
        if (l->host) { for (int k = 1; k < LAN_PLAYERS; k++) if (l->player[k].present) { o.n -= 4; put(&o, l->key[k], 4); send_to(l, &o, l->peer[k].addr, l->peer[k].port); } }
        else send_to(l, &o, l->peer[0].addr, l->peer[0].port);
    }
    stop(l, LAN_OFF, LAN_WHY_NONE);
}
static LanPlayer *own(Lan *l) { return !l ? NULL : l->slot >= 0 ? &l->player[l->slot] : l->state == LAN_JOINING ? &l->player[1] : NULL; }
static int players(const Lan *l) { int n = 0; for (int k = 0; k < LAN_PLAYERS; k++) n += l->player[k].present; return n; }

static void hear_pose(LanPlayer *p, const LanPose *pose, double now) {
    if (p->has_pose && (int32_t)(pose->tick - p->pose.tick) <= 0) return;      /* late or repeated */
    p->before = p->has_pose ? p->pose : *pose; p->pose = *pose; p->has_pose = 1; p->heard = now;
}
static void answer_no(Lan *l, int why, uint32_t id, uint32_t key, const unsigned char addr[4], uint16_t port) {
    unsigned char b[PACKET]; Out o;
    begin(&o, b, MSG_NO, id); put(&o, key, 4); put(&o, (uint32_t)why, 1); send_to(l, &o, addr, port);
}
static void host_hears(Lan *l, In *i, const unsigned char addr[4], uint16_t port, double now) {
    uint32_t key = get(i, 4), seq = get(i, 4); LanPlayer in; int slot = -1, spare = -1;
    get_player(i, &in);
    if (i->bad || i->at != i->n || !key || !seq || !in.present || !in.name[0]) return;
    for (int k = 1; k < LAN_PLAYERS; k++) {
        if (l->player[k].present && l->key[k] == key && l->peer[k].port == port && !memcmp(l->peer[k].addr, addr, 4)) slot = k;
        else if (!l->player[k].present && spare < 0) spare = k;
    }
    if (slot < 0) {
        if ((int32_t)seq<=0) return;
        for (unsigned k=0;k<l->retired_count;k++) if (l->retired[k]==key) return;
        if (l->retired_count==64 || in.loaded || in.finished || in.quit || in.has_pose) return;
        if (l->state != LAN_LOBBY || spare < 0) { answer_no(l, l->state != LAN_LOBBY ? LAN_WHY_RACING : LAN_WHY_FULL, l->id, key, addr, port); return; }
        slot = spare; l->seen[slot]=0; memset(&l->player[slot], 0, sizeof l->player[slot]);
        l->key[slot] = key; memcpy(l->peer[slot].addr, addr, 4); l->peer[slot].port = port;
    }
    if ((int32_t)(seq-l->seen[slot]) <= 0) return;
    l->seen[slot]=seq;
    LanPlayer *p = &l->player[slot];
    l->heard[slot] = now; p->present = 1;
    memcpy(p->name, in.name, LAN_NAME);
    if (l->state == LAN_LOBBY) { memcpy(p->car, in.car, LAN_CAR); p->ready = in.ready; }
    else if (l->state <= LAN_RACE) {
        if (in.loaded) p->loaded = 1;
        if (in.has_pose && l->state == LAN_RACE) hear_pose(p, &in.pose, now);
        if (in.finished && !p->finished && l->state == LAN_RACE) { p->finished = 1; p->finish_tick = in.finish_tick; }
        if (in.quit) p->quit = 1;
    }
}
static void client_hears(Lan *l, In *i, double now) {
    uint32_t key = get(i, 4), seq = get(i, 4), state = get(i, 1), slot = get(i, 1), go_ms = get(i, 4); LanRace race; LanPlayer all[LAN_PLAYERS];
    get_race(i, &race);
    for (int k = 0; k < LAN_PLAYERS; k++) get_player(i, &all[k]);
    if (i->bad || i->at != i->n || !seq || (int32_t)(seq-l->seen[0]) <= 0 || !all[0].present || key != l->key[0] || state < LAN_LOBBY || state > LAN_RESULTS || slot < 1 || slot >= LAN_PLAYERS || !all[slot].present || (state<=LAN_COUNTDOWN ? go_ms>60000 : go_ms>86400000)) return;
    /* A newer datagram cannot rewind a round or replace an accepted grid. */
    if (l->state>=LAN_LOADING) {
        if (state<(uint32_t)l->state && !(l->state==LAN_RESULTS && state==LAN_LOBBY)) return;
        if (state!=LAN_LOBBY && (race.event!=l->race.event || race.laps!=l->race.laps ||
            race.seed!=l->race.seed || race.reverse!=l->race.reverse ||
            race.traffic!=l->race.traffic || race.opponents!=l->race.opponents ||
            (l->race.grid_ready && (!race.grid_ready || memcmp(race.grid,l->race.grid,sizeof race.grid))))) return;
    }
    if (l->state == LAN_JOINING) { l->player[slot] = l->player[1]; if (slot != 1) memset(&l->player[1], 0, sizeof l->player[1]); l->slot = (int)slot; }
    else if (l->slot != (int)slot) return;
    l->seen[0]=seq;
    l->heard[0] = now; l->race = race;
    if (state == LAN_LOBBY && l->state != LAN_LOBBY) {                  /* a new round */
        LanPlayer *p = &l->player[slot]; p->ready = p->loaded = p->finished = p->quit = p->has_pose = 0;
    }
    if (state == LAN_COUNTDOWN) {                                       /* the quickest packet is the truest clock */
        double go = now + go_ms / 1000.0;
        if (l->state != LAN_COUNTDOWN || go < l->go_at) l->go_at = go;
    }
    if (state==LAN_RACE || state==LAN_RESULTS) {
        double go=now-go_ms/1000.0;
        if (l->state<LAN_COUNTDOWN || !l->go_at || go<l->go_at) l->go_at=go;
    }
    l->state = (int)state;
    for (int k = 0; k < LAN_PLAYERS; k++) if (k != (int)slot) {
        LanPlayer *p = &l->player[k], old = *p;
        *p = all[k]; p->has_pose = old.has_pose && p->present; p->pose = old.pose; p->before = old.before; p->heard = old.heard;
        if (state == LAN_LOBBY || state == LAN_LOADING) p->has_pose = 0;
        else if (all[k].has_pose) hear_pose(p, &all[k].pose, now);
    }
}
static uint32_t stamp(double now);
void lan_receive(Lan *l, const unsigned char *data, size_t len, const unsigned char addr[4], uint16_t port, double now) {
    if (!l || !data || len < 10 || len > PACKET || !port || !lan_local_address(addr) || !isfinite(now) || now < 0) return;
    if (now-l->budget_at >= 1) {l->budget_at=now;l->budget=0;}
    if (l->budget >= 128) return;
    l->budget++;
    In i = { data, len, 0, 0 };
    if (!l || l->state == LAN_OFF || get(&i, 4) != MAGIC || i.bad) return;
    uint32_t version = get(&i, 1), type = get(&i, 1), id = get(&i, 4);
    if (i.bad) return;
    if (l->host) {
        if (type == MSG_ASK) {
            if (version!=VERSION || len!=14 || !valid_race(&l->race)) return;
            if (now-l->answer_at >= 1) {l->answer_at=now;l->answers=0;}
            if (++l->answers > 4) return;
            unsigned char b[PACKET]; Out o;
            begin(&o, b, MSG_GAME, l->id); puts_(&o, l->player[0].name, LAN_NAME); put(&o, (uint32_t)players(l), 1);
            put(&o, l->state == LAN_LOBBY && players(l) < LAN_PLAYERS, 1); put_race(&o, &l->race); put(&o, get(&i, 4), 4); send_to(l, &o, addr, port);
            return;
        }
        if (id != l->id) return;
        if (version != VERSION) { if (type == MSG_ME && len>=18) answer_no(l, LAN_WHY_VERSION, id, get(&i, 4), addr, port); return; }
        if (type == MSG_ME) host_hears(l, &i, addr, port, now);
        else if (type == MSG_BYE) {
            uint32_t key = get(&i, 4);
            for (int k = 1; k < LAN_PLAYERS; k++) if (l->player[k].present && !i.bad && i.at==i.n && l->key[k] == key && l->peer[k].port==port && !memcmp(l->peer[k].addr,addr,4)) l->heard[k] = -1e9;
        }
        return;
    }
    if (type == MSG_GAME && l->state == LAN_SEARCHING && version == VERSION) {
        LanGame g; int k;
        memset(&g, 0, sizeof g); gets_(&i, g.name, LAN_NAME); g.players = (int)get(&i, 1); g.open = (int)get(&i, 1); get_race(&i, &g.race);
        uint32_t ms = stamp(now) - get(&i, 4); g.ms = ms < 999 ? (int)ms : 999;
        if (i.bad || i.at!=i.n || !id || g.players < 1 || g.players > LAN_PLAYERS || g.open>1) return;
        g.id = id; memcpy(g.addr, addr, 4); g.port = port; g.heard = now;
        for (k = 0; k < l->games && l->game[k].id != id; k++) {}
        if (k == LAN_FOUND) return;
        if (k == l->games) l->games++;
        l->game[k] = g;
        return;
    }
    if (l->state < LAN_JOINING || l->state > LAN_RESULTS || id != l->id || memcmp(addr, l->peer[0].addr, 4) || port != l->peer[0].port) return;
    if (type == MSG_ALL && version == VERSION) client_hears(l, &i, now);
    else if (type == MSG_NO || type == MSG_BYE) {
        uint32_t key = get(&i, 4), why = type == MSG_NO ? get(&i, 1) : LAN_WHY_HOST_LEFT;
        if (!i.bad && i.at==i.n && version==VERSION && why<=LAN_WHY_HOST_LEFT && key == l->key[0] && (type == MSG_BYE || l->state == LAN_JOINING)) stop(l, LAN_LOST, (int)why);
    }
}
static void send_state(Lan *l, double now) {
    unsigned char b[PACKET]; Out o;
    if (!l->host) {
        begin(&o, b, MSG_ME, l->id); put(&o, l->key[0], 4); put(&o, ++l->sequence, 4); put_player(&o, own(l)); send_to(l, &o, l->peer[0].addr, l->peer[0].port);
        return;
    }
    for (int k = 1; k < LAN_PLAYERS; k++) if (l->player[k].present) {
        double go = l->state == LAN_COUNTDOWN ? (l->go_at - now) * 1000 :
            (l->state==LAN_RACE || l->state==LAN_RESULTS) ? (now-l->go_at)*1000 : 0;
        if (go>86400000) go=86400000;
        begin(&o, b, MSG_ALL, l->id); put(&o, l->key[k], 4); put(&o, ++l->sequence, 4); put(&o, (uint32_t)l->state, 1); put(&o, (uint32_t)k, 1); put(&o, (uint32_t)(go > 0 ? go : 0), 4);
        put_race(&o, &l->race);
        for (int j = 0; j < LAN_PLAYERS; j++) put_player(&o, &l->player[j]);
        send_to(l, &o, l->peer[k].addr, l->peer[k].port);
    }
}
/* The time in the question comes back in the answer. */
static uint32_t stamp(double now) { return (uint32_t)fmod(fmod(now, 4294967.296) * 1000, 4294967296.0); }
static void begin_ask(Out *o, unsigned char *b, double now) { begin(o, b, MSG_ASK, 0); put(o, stamp(now), 4); }
static double silence_limit(const Lan *l) { return l->state <= LAN_LOADING ? LOADING_TIMEOUT : TIMEOUT; }
void lan_update(Lan *l, double now) {
    if (!l || !isfinite(now) || now < l->now) return;
    double gap = now - l->now;                                      /* while this game itself stood still it heard nobody: not their silence */
    if (l->now > 0 && gap > 1) {
        for (int k = 0; k < LAN_PLAYERS; k++) l->heard[k] += gap;
        for (int k = 0; k < l->games; k++) l->game[k].heard += gap;
    }
    l->now = now;
    if (l->sock == LAN_BAD_SOCKET) {
#ifdef LAN_TEST
        if (!lan_test_no_sockets) return;
#else
        return;
#endif
    }
    for (int k = 0; k < 256 && l->sock != LAN_BAD_SOCKET; k++) {                 /* bounded: a flood must not stop the game */
        unsigned char b[PACKET + 1], addr[4]; struct sockaddr_in a; LanSocklen n = sizeof a;
        long got = (long)recvfrom(l->sock, (char *)b, sizeof b, 0, (struct sockaddr *)&a, &n);
        if (got < 0) break;
        if (got > PACKET || a.sin_family != AF_INET) continue;
        memcpy(addr, &a.sin_addr, 4); lan_receive(l, b, (size_t)got, addr, ntohs(a.sin_port), now);
    }
    if (l->state == LAN_SEARCHING) {
        if (now - l->last_ask >= 1) {
            static const unsigned char everyone[4] = {255, 255, 255, 255}, here[4] = {127, 0, 0, 1};
            unsigned char b[PACKET]; Out o;
            begin_ask(&o, b, now);
            if (l->ask[0]) send_to(l, &o, l->ask, l->ask_port);
            else {send_to(l,&o,everyone,l->ask_port);send_to(l,&o,here,l->ask_port);}
            l->last_ask = now;
        }
        for (int k = 0; k < l->games; ) if (now - l->game[k].heard > TIMEOUT) l->game[k] = l->game[--l->games]; else k++;
        return;
    }
    if (l->state < LAN_JOINING || l->state > LAN_RESULTS) return;
    if (l->host) {
        int all_loaded = 1, all_done = 1;
        for (int k = 0; k < LAN_PLAYERS; k++) {
            LanPlayer *p = &l->player[k];
            if (!p->present) continue;
            if (k && now - l->heard[k] > silence_limit(l)) { if (l->retired_count<64) l->retired[l->retired_count++]=l->key[k]; memset(p, 0, sizeof *p); l->key[k] = 0; continue; }
            all_loaded &= p->loaded; all_done &= p->finished || p->quit;
        }
        if (l->state == LAN_LOADING && all_loaded) { l->state = LAN_COUNTDOWN; l->go_at = now + COUNTDOWN; }
        if (l->state == LAN_RACE && all_done) l->state = LAN_RESULTS;
    } else if (now - l->heard[0] > silence_limit(l)) { stop(l, LAN_LOST, LAN_WHY_TIMEOUT); return; }
    if (l->state == LAN_COUNTDOWN && now >= l->go_at) l->state = LAN_RACE;
    if (now - l->last_sent >= (l->state == LAN_RACE || l->state == LAN_COUNTDOWN ? 1 / 30.0 : .1) - 1e-6 || l->last_sent < 0) { l->last_sent = now; send_state(l, now); }
}

int lan_state(const Lan *l) { return l ? l->state : LAN_OFF; }
int lan_why(const Lan *l) { return l ? l->why : LAN_WHY_NONE; }
int lan_is_host(const Lan *l) { return l && l->host; }
int lan_slot(const Lan *l) { return l ? l->slot : -1; }
uint16_t lan_port(const Lan *l) { return l ? l->port : 0; }
const LanPlayer *lan_player(const Lan *l, int k) { return l && k >= 0 && k < LAN_PLAYERS && l->player[k].present ? &l->player[k] : NULL; }
const LanRace *lan_race(const Lan *l) { return l ? &l->race : NULL; }
double lan_go_in(const Lan *l, double now) { return l && l->state == LAN_COUNTDOWN && l->go_at > now ? l->go_at - now : 0; }
double lan_race_time(const Lan *l, double now) { return l && (l->state == LAN_RACE || l->state == LAN_RESULTS) && now > l->go_at ? now - l->go_at : 0; }
void lan_set_car(Lan *l, const char *car) { LanPlayer *p = own(l); if (p && l->state <= LAN_LOBBY) copy(p->car, car, LAN_CAR); }
void lan_set_ready(Lan *l, int ready) { LanPlayer *p = own(l); if (p && l->state <= LAN_LOBBY) p->ready = !!ready; }
void lan_set_race(Lan *l, const LanRace *race) { if (l && valid_race(race) && l->host && l->state == LAN_LOBBY) l->race = *race; }
int lan_start(Lan *l, const LanRace *race) {
    if (!l || !l->host || !valid_race(race) || l->state != LAN_LOBBY || players(l) < 2) return 0;
    for (int k = 0; k < LAN_PLAYERS; k++) if (l->player[k].present && !l->player[k].ready) return 0;
    l->race = *race; l->race.grid_ready=0;memset(l->race.grid,0,sizeof l->race.grid);l->state = LAN_LOADING;
    return 1;
}
int lan_set_grid(Lan *l, const float grid[2][4]) {
    if (!l || !grid || !l->host || l->state!=LAN_LOADING) return 0;
    for (int k=0;k<2;k++) for (int j=0;j<4;j++)
        if (!isfinite(grid[k][j]) || fabsf(grid[k][j])>(j==3?100:1e5f)) return 0;
    memcpy(l->race.grid,grid,sizeof l->race.grid);l->race.grid_ready=1;return 1;
}
void lan_loaded(Lan *l) { LanPlayer *p = own(l); if (p && l->state == LAN_LOADING) p->loaded = 1; }
void lan_pose(Lan *l, const LanPose *pose) { LanPlayer *p = own(l); if (p && pose && l->state == LAN_RACE) hear_pose(p, pose, l->now); }
void lan_finished(Lan *l, uint32_t tick) { LanPlayer *p = own(l); if (p && l->state == LAN_RACE && !p->finished) { p->finished = 1; p->finish_tick = tick; } }
void lan_lobby(Lan *l) {
    if (!l || !l->host || l->state != LAN_RESULTS) return;
    for (int k = 0; k < LAN_PLAYERS; k++) { LanPlayer *p = &l->player[k]; p->ready = p->loaded = p->finished = p->quit = p->has_pose = 0; p->finish_tick = 0; }
    l->state = LAN_LOBBY;
}
static float turn(float a, float b, float t) { return a + remainderf(b - a, 6.2831853f) * t; }
int lan_sample(const LanPlayer *p, double tick, double hz, LanPose *out) {
    if (!p || !p->has_pose || !out || !isfinite(tick) || !isfinite(hz) || !(hz > 0)) return 0;
    const LanPose *a = &p->before, *b = &p->pose; double ahead = tick - b->tick, span = (double)b->tick - a->tick;
    *out = *b;
    if (ahead >= 0 || !(span > 0)) {
        if (ahead < 0) ahead = 0;
        if (ahead > hz / 4) ahead = hz / 4;
        for (int k = 0; k < 3; k++) out->pos[k] += b->vel[k] * (float)(ahead / hz);
        if (span > 0) out->heading = turn(b->heading, b->heading + remainderf(b->heading - a->heading, 6.2831853f), (float)(ahead / span > 2 ? 2 : ahead / span));
        return 1;
    }
    float t = (float)(1 + ahead / span);
    if (t < 0) t = 0;
    for (int k = 0; k < 3; k++) { out->pos[k] = a->pos[k] + (b->pos[k] - a->pos[k]) * t; out->vel[k] = a->vel[k] + (b->vel[k] - a->vel[k]) * t; }
    out->heading = turn(a->heading, b->heading, t); out->pitch = turn(a->pitch, b->pitch, t); out->roll = turn(a->roll, b->roll, t); out->steer = a->steer + (b->steer - a->steer) * t;
    return 1;
}
