/* SPDX-License-Identifier: GPL-3.0-or-later
 * stunpunchd - STUN NAT traversal daemon for OpenWrt/ImmortalWrt.
 *
 * One-sided "punch channel" model (same as Lucky's STUN 穿透):
 *   1. keep the NAT mapping of a local channel port alive via STUN traffic
 *   2. learn the external (public) ip:port from STUN XOR-MAPPED-ADDRESS
 *   3. optionally relay traffic from the channel port to a LAN target
 *   4. open the firewall for the external port on demand
 *
 * UDP: one socket does keepalive + relay.
 * TCP: SO_REUSEPORT listener + an outbound "hold" connection bound to the
 *      same port; cone NATs forward new inbound connections to the listener.
 */
#define _GNU_SOURCE
#include "stun.h"
#include "config.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <time.h>
#include <poll.h>
#include <syslog.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/prctl.h>
#include <netdb.h>
#include <arpa/inet.h>
#include <netinet/in.h>

#define MAX_CLIENTS   16   /* UDP relay clients per rule  */
#define MAX_CONNS     32   /* TCP relay connections per rule */
#define RECV_BUF      2048
#define STATUS_PATH   "/var/run/stunpunch/status.json"
#define DEFAULT_CONF  "/etc/config/stunpunch"

static const char *g_conf_path = DEFAULT_CONF;
static const char *g_status_path = NULL;   /* env override for testing */

/* ---------------- runtime state ---------------- */

typedef struct {
    struct sockaddr_storage cli;
    socklen_t clen;
    int      tfd;           /* connected UDP socket to target */
    time_t   last;
    int      used;
} udp_client_t;

typedef struct {
    int      cfd, tfd;
    int      c_open, t_open, t_connecting;
    time_t   last;
    int      used;
} tcp_conn_t;

typedef struct {
    stun_rule_t cfg;
    int      udp_fd;        /* punched channel socket (UDP)      */
    int      lsn_fd;        /* TCP listener on channel port      */
    int      hold_fd;       /* TCP hold/keepalive connection     */
    struct sockaddr_storage mapped;
    socklen_t mapped_len;
    int      have_mapped;
    time_t   started, last_ok;
    uint64_t bin, bout;
    int      fw_port;
    int      fails;
    udp_client_t clients[MAX_CLIENTS];
    tcp_conn_t   conns[MAX_CONNS];
} rt_rule_t;

static stun_cfg_t g_cfg;
static rt_rule_t  g_rules[MAX_RULES];
static int        g_nrules;
static nat_type_t g_nat = NAT_UNKNOWN;
static volatile sig_atomic_t g_running = 1;
static volatile sig_atomic_t g_reload = 1;
static int        g_debug;

#define LOG(fmt, ...) do { \
    syslog(LOG_INFO, fmt, ##__VA_ARGS__); \
    if (g_debug) fprintf(stderr, "[stunpunchd] " fmt "\n", ##__VA_ARGS__); \
} while (0)

#define LOGE(fmt, ...) do { \
    syslog(LOG_ERR, fmt, ##__VA_ARGS__); \
    fprintf(stderr, "[stunpunchd] error: " fmt "\n", ##__VA_ARGS__); \
} while (0)

/* ---------------- firewall helpers (fw4/nftables) ---------------- */

static void fw_flush_port(int proto, int port)
{
    char cmd[512], tag[64];
    snprintf(tag, sizeof(tag), "stunpunch:%d:%s", port, proto ? "tcp" : "udp");
    /* delete every rule carrying our comment+port tag */
    snprintf(cmd, sizeof(cmd),
             "for h in $(nft -a list chain inet fw4 input 2>/dev/null | "
             "grep -F 'comment \\\"%s\\\"' | sed -n 's/.*handle \\([0-9]*\\).*/\\1/p'); do "
             "nft delete rule inet fw4 input handle $h 2>/dev/null; done", tag);
    if (system(cmd) == -1) LOGE("fw flush failed");
}

static void fw_open_port(int proto, int port)
{
    char cmd[512], tag[64];
    snprintf(tag, sizeof(tag), "stunpunch:%d:%s", port, proto ? "tcp" : "udp");
    snprintf(cmd, sizeof(cmd),
             "nft list chain inet fw4 input 2>/dev/null | grep -qF 'comment \\\"%s\\\"' || "
             "nft insert rule inet fw4 input position 0 %s dport %d accept "
             "comment \\\"%s\\\" 2>/dev/null",
             tag, proto ? "tcp" : "udp", port, tag);
    if (system(cmd) == -1) LOGE("fw open failed");
}

/* ---------------- sockets ---------------- */

static void set_nb(int fd)
{
    int fl = fcntl(fd, F_GETFL, 0);
    if (fl >= 0) fcntl(fd, F_SETFL, fl | O_NONBLOCK);
}

static int tcp_listen_port(uint16_t port, const char *bind_ip, const char *dev)
{
    int fd, one = 1;
    struct sockaddr_in sin;
    fd = socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0) return -1;
    setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &one, sizeof(one));
    setsockopt(fd, SOL_SOCKET, SO_REUSEPORT, &one, sizeof(one));
    if (dev && *dev)
        setsockopt(fd, SOL_SOCKET, SO_BINDTODEVICE, dev, strlen(dev) + 1);
    memset(&sin, 0, sizeof(sin));
    sin.sin_family = AF_INET;
    sin.sin_port = htons(port);
    if (bind_ip && *bind_ip) inet_pton(AF_INET, bind_ip, &sin.sin_addr);
    if (bind(fd, (struct sockaddr *)&sin, sizeof(sin)) < 0) {
        close(fd); return -1;
    }
    if (listen(fd, 16) < 0) {
        close(fd); return -1;
    }
    return fd;
}

/* outbound hold connection bound to the channel port (TCP keepalive + mapping) */
static int tcp_hold_connect(const rt_rule_t *r)
{
    int fd, one = 1;
    struct sockaddr_in bsin;
    struct sockaddr_storage dst;
    socklen_t dlen = 0;
    struct timeval tv = { .tv_sec = 3, .tv_usec = 0 };
    struct addrinfo hints, *res = NULL;
    char portstr[8];

    memset(&hints, 0, sizeof(hints));
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_STREAM;
    snprintf(portstr, sizeof(portstr), "%u", g_cfg.servers[0].port);
    if (getaddrinfo(g_cfg.servers[0].host, portstr, &hints, &res) != 0 || !res)
        return -1;
    memset(&dst, 0, sizeof(dst));
    memcpy(&dst, res->ai_addr, res->ai_addrlen);
    dlen = res->ai_addrlen;
    freeaddrinfo(res);

    fd = socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0) return -1;
    setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &one, sizeof(one));
    setsockopt(fd, SOL_SOCKET, SO_REUSEPORT, &one, sizeof(one));
    if (r->cfg.bind_device[0])
        setsockopt(fd, SOL_SOCKET, SO_BINDTODEVICE, r->cfg.bind_device,
                   strlen(r->cfg.bind_device) + 1);
    memset(&bsin, 0, sizeof(bsin));
    bsin.sin_family = AF_INET;
    bsin.sin_port = htons(r->cfg.channel_port);
    if (r->cfg.bind_ip[0]) inet_pton(AF_INET, r->cfg.bind_ip, &bsin.sin_addr);
    if (bind(fd, (struct sockaddr *)&bsin, sizeof(bsin)) < 0) {
        close(fd); return -1;
    }
    setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));
    setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
    if (connect(fd, (struct sockaddr *)&dst, dlen) < 0) {
        close(fd); return -1;
    }
    return fd;
}

/* STUN Binding over the hold connection -> learn external mapping */
static int tcp_hold_binding(int fd, int timeout_ms,
                            struct sockaddr_storage *mapped, socklen_t *mapped_len)
{
    struct timeval tv;
    uint8_t req[32], resp[512], hdr[2];
    size_t rlen, need, got = 0;
    ssize_t n;

    tv.tv_sec = timeout_ms / 1000;
    tv.tv_usec = (timeout_ms % 1000) * 1000;
    setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));

    rlen = stun_build_request(req, 0);
    hdr[0] = (uint8_t)(rlen >> 8);
    hdr[1] = (uint8_t)(rlen & 0xff);
    if (write(fd, hdr, 2) != 2 || write(fd, req, rlen) != (ssize_t)rlen) return -1;
    if (read(fd, hdr, 2) != 2) return -1;
    need = ((size_t)hdr[0] << 8) | hdr[1];
    if (need == 0 || need > sizeof(resp)) return -1;
    while (got < need) {
        n = read(fd, resp + got, need - got);
        if (n <= 0) return -1;
        got += (size_t)n;
    }
    if (!is_stun_response(resp, need)) return -1;
    return stun_parse_response(resp, need, mapped, mapped_len);
}

/* ---------------- rule lifecycle ---------------- */

static void rule_close(rt_rule_t *r)
{
    if (r->fw_port > 0) {
        fw_flush_port(r->cfg.proto, r->fw_port);
        r->fw_port = 0;
    }
    for (int i = 0; i < MAX_CLIENTS; i++)
        if (r->clients[i].used) { close(r->clients[i].tfd); r->clients[i].used = 0; }
    for (int i = 0; i < MAX_CONNS; i++) {
        if (r->conns[i].used) {
            close(r->conns[i].cfd);
            close(r->conns[i].tfd);
            r->conns[i].used = 0;
        }
    }
    if (r->udp_fd >= 0)  { close(r->udp_fd);  r->udp_fd = -1; }
    if (r->lsn_fd >= 0)  { close(r->lsn_fd);  r->lsn_fd = -1; }
    if (r->hold_fd >= 0) { close(r->hold_fd); r->hold_fd = -1; }
}

static int rule_open(rt_rule_t *r)
{
    rule_close(r);
    r->have_mapped = 0;
    r->started = time(NULL);
    r->fails = 0;

    if (!r->cfg.proto) {
        r->udp_fd = stun_udp_socket(r->cfg.bind_ip[0] ? r->cfg.bind_ip : NULL,
                                    r->cfg.bind_device[0] ? r->cfg.bind_device : NULL,
                                    r->cfg.channel_port);
        if (r->udp_fd < 0) {
            LOGE("rule '%s': cannot bind udp port %u (%s)", r->cfg.name,
                 r->cfg.channel_port, strerror(errno));
            return -1;
        }
    } else {
        r->lsn_fd = tcp_listen_port(r->cfg.channel_port,
                                    r->cfg.bind_ip[0] ? r->cfg.bind_ip : NULL,
                                    r->cfg.bind_device[0] ? r->cfg.bind_device : NULL);
        if (r->lsn_fd < 0) {
            LOGE("rule '%s': cannot listen tcp port %u (%s)", r->cfg.name,
                 r->cfg.channel_port, strerror(errno));
            return -1;
        }
    }
    LOG("rule '%s' started (%s channel port %u)",
        r->cfg.name, r->cfg.proto ? "tcp" : "udp", r->cfg.channel_port);
    return 0;
}

static void rules_setup(void)
{
    for (int i = 0; i < g_nrules; i++) rule_close(&g_rules[i]);
    memset(g_rules, 0, sizeof(g_rules));
    g_nrules = 0;

    if (cfg_load(g_conf_path, &g_cfg) < 0) {
        LOGE("cannot read %s", g_conf_path);
        return;
    }
    for (int i = 0; i < g_cfg.nrules && g_nrules < MAX_RULES; i++) {
        if (!g_cfg.rules[i].enabled) continue;
        rt_rule_t *r = &g_rules[g_nrules++];
        memset(r, 0, sizeof(*r));
        r->cfg = g_cfg.rules[i];
        r->udp_fd = r->lsn_fd = r->hold_fd = -1;
        rule_open(r);
    }
    LOG("config loaded: %d rule(s) active", g_nrules);
}

/* ---------------- status ---------------- */

static void json_escape(const char *s, char *out, size_t outlen)
{
    size_t o = 0;
    for (; *s && o + 2 < outlen; s++) {
        if (*s == '"' || *s == '\\') out[o++] = '\\';
        out[o++] = *s;
    }
    out[o] = '\0';
}

static void status_write(void)
{
    char tmp[128], addr[80], name[128], ip[64];
    FILE *fp;
    time_t now = time(NULL);
    const char *sp = g_status_path ? g_status_path : STATUS_PATH;

    if (!g_status_path && mkdir("/var/run/stunpunch", 0755) < 0 && errno != EEXIST) return;
    snprintf(tmp, sizeof(tmp), "%s.tmp", sp);
    fp = fopen(tmp, "w");
    if (!fp) return;

    if (g_rules[0].have_mapped) {
        struct sockaddr_storage *m = &g_rules[0].mapped;
        if (m->ss_family == AF_INET) {
            inet_ntop(AF_INET, &((struct sockaddr_in *)m)->sin_addr, ip, sizeof(ip));
        } else {
            snprintf(ip, sizeof(ip), "?");
        }
    } else {
        snprintf(ip, sizeof(ip), "-");
    }

    fprintf(fp, "{\"updated\":%lld,\"nat_type\":\"%s\",\"nat_type_en\":\"%s\",\"public_ip\":\"%s\",\"rules\":[",
            (long long)now, nat_type_name(g_nat), nat_type_name_en(g_nat), ip);

    for (int i = 0; i < g_nrules; i++) {
        rt_rule_t *r = &g_rules[i];
        int online = r->have_mapped && (now - r->last_ok) < (time_t)(g_cfg.interval * 3);
        json_escape(r->cfg.name, name, sizeof(name));
        if (r->have_mapped) addr_to_str(&r->mapped, addr, sizeof(addr));
        else snprintf(addr, sizeof(addr), "-");
        fprintf(fp, "%s{\"name\":\"%s\",\"proto\":\"%s\",\"channel_port\":%u,"
                    "\"external\":\"%s\",\"target\":\"%s:%u\",\"online\":%s,"
                    "\"uptime\":%lld,\"bytes_in\":%llu,\"bytes_out\":%llu}",
                i ? "," : "", name, r->cfg.proto ? "tcp" : "udp",
                r->cfg.channel_port, addr,
                r->cfg.target_ip, r->cfg.target_port,
                online ? "true" : "false",
                (long long)(r->started ? now - r->started : 0),
                (unsigned long long)r->bin, (unsigned long long)r->bout);
    }
    fprintf(fp, "]}");
    fclose(fp);
    rename(tmp, sp);
}

/* ---------------- keepalive / mapping refresh ---------------- */

static void rule_keepalive(rt_rule_t *r)
{
    struct sockaddr_storage mapped;
    socklen_t mlen = sizeof(mapped);
    int rc = -1;

    if (!r->cfg.proto) {
        if (r->udp_fd < 0) rule_open(r);
        if (r->udp_fd >= 0)
            rc = stun_binding_udp_fd(r->udp_fd, &g_cfg.servers[0], 2500, &mapped, &mlen);
    } else {
        if (r->hold_fd < 0) r->hold_fd = tcp_hold_connect(r);
        if (r->hold_fd >= 0) {
            rc = tcp_hold_binding(r->hold_fd, 2500, &mapped, &mlen);
            if (rc < 0) {   /* hold connection died: reconnect */
                close(r->hold_fd);
                r->hold_fd = tcp_hold_connect(r);
                if (r->hold_fd >= 0)
                    rc = tcp_hold_binding(r->hold_fd, 2500, &mapped, &mlen);
            }
        }
    }

    if (rc == 0) {
        char a[80];
        r->mapped = mapped;
        r->mapped_len = mlen;
        r->have_mapped = 1;
        r->last_ok = time(NULL);
        r->fails = 0;
        addr_to_str(&mapped, a, sizeof(a));

        if (g_cfg.auto_firewall) {
            uint16_t ext_port = 0;
            if (mapped.ss_family == AF_INET)
                ext_port = ntohs(((struct sockaddr_in *)&mapped)->sin_port);
            if (ext_port && r->fw_port != ext_port) {
                if (r->fw_port > 0) fw_flush_port(r->cfg.proto, r->fw_port);
                fw_open_port(r->cfg.proto, ext_port);
                r->fw_port = ext_port;
            }
        }
    } else if (r->cfg.check_enabled && r->have_mapped) {
        if (++r->fails >= 3) {
            LOG("rule '%s': channel lost, rebinding", r->cfg.name);
            rule_open(r);       /* force fresh mapping */
        }
    }
}

/* ---------------- relay: UDP ---------------- */

static void udp_handle_read(rt_rule_t *r)
{
    uint8_t buf[RECV_BUF];
    struct sockaddr_storage src;
    socklen_t slen = sizeof(src);
    ssize_t n = recvfrom(r->udp_fd, buf, sizeof(buf), 0, (struct sockaddr *)&src, &slen);

    if (n <= 0) return;

    /* STUN keepalive response? */
    if (is_stun_response(buf, (size_t)n)) {
        struct sockaddr_storage mapped;
        socklen_t mlen = sizeof(mapped);
        if (stun_parse_response(buf, (size_t)n, &mapped, &mlen) == 0) {
            r->mapped = mapped;
            r->mapped_len = mlen;
            r->have_mapped = 1;
            r->last_ok = time(NULL);
            r->fails = 0;
        }
        return;
    }

    if (!r->cfg.local_forward || !r->cfg.target_ip[0]) return;

    /* find or create a relay slot for this client */
    udp_client_t *c = NULL, *victim = NULL;
    for (int i = 0; i < MAX_CLIENTS; i++) {
        if (r->clients[i].used &&
            r->clients[i].clen == slen &&
            memcmp(&r->clients[i].cli, &src, slen) == 0) {
            c = &r->clients[i];
            break;
        }
    }
    if (!c) {
        for (int i = 0; i < MAX_CLIENTS; i++) {
            if (!r->clients[i].used) { victim = &r->clients[i]; break; }
            if (!victim || r->clients[i].last < victim->last)
                victim = &r->clients[i];
        }
        c = victim;
    }
    if (!c) return;

    if (!c->used) {
        struct sockaddr_in t;
        c->tfd = stun_udp_socket(NULL, NULL, 0);
        if (c->tfd < 0) return;
        memset(&t, 0, sizeof(t));
        t.sin_family = AF_INET;
        t.sin_port = htons(r->cfg.target_port);
        if (inet_pton(AF_INET, r->cfg.target_ip, &t.sin_addr) != 1 ||
            connect(c->tfd, (struct sockaddr *)&t, sizeof(t)) < 0) {
            close(c->tfd);
            return;
        }
        c->cli = src;
        c->clen = slen;
        c->used = 1;
    } else if (c->used && (c->clen != slen || memcmp(&c->cli, &src, slen) != 0)) {
        /* evicted slot reused for a new client */
        close(c->tfd);
        c->used = 0;
        return;
    }
    c->last = time(NULL);
    if (send(c->tfd, buf, (size_t)n, 0) > 0) r->bout += (uint64_t)n;
}

static void udp_handle_target(rt_rule_t *r, udp_client_t *c)
{
    uint8_t buf[RECV_BUF];
    ssize_t n = recv(c->tfd, buf, sizeof(buf), 0);
    if (n <= 0) {
        close(c->tfd);
        c->used = 0;
        return;
    }
    if (sendto(r->udp_fd, buf, (size_t)n, 0, (struct sockaddr *)&c->cli, c->clen) > 0)
        r->bin += (uint64_t)n;
}

/* ---------------- relay: TCP ---------------- */

static int tcp_connect_target(const rt_rule_t *r)
{
    int fd = socket(AF_INET, SOCK_STREAM, 0);
    struct sockaddr_in t;
    if (fd < 0) return -1;
    memset(&t, 0, sizeof(t));
    t.sin_family = AF_INET;
    t.sin_port = htons(r->cfg.target_port);
    if (inet_pton(AF_INET, r->cfg.target_ip, &t.sin_addr) != 1) {
        close(fd); return -1;
    }
    set_nb(fd);
    if (connect(fd, (struct sockaddr *)&t, sizeof(t)) < 0 && errno != EINPROGRESS) {
        close(fd); return -1;
    }
    return fd;
}

static void tcp_handle_accept(rt_rule_t *r)
{
    struct sockaddr_storage src;
    socklen_t slen = sizeof(src);
    int cfd = accept(r->lsn_fd, (struct sockaddr *)&src, &slen);
    tcp_conn_t *slot = NULL;

    if (cfd < 0) return;

    if (!r->cfg.local_forward || !r->cfg.target_ip[0]) {
        close(cfd);
        return;
    }
    for (int i = 0; i < MAX_CONNS; i++) {
        if (!r->conns[i].used) { slot = &r->conns[i]; break; }
    }
    if (!slot) { close(cfd); return; }

    slot->tfd = tcp_connect_target(r);
    if (slot->tfd < 0) { close(cfd); return; }
    set_nb(cfd);
    slot->cfd = cfd;
    slot->c_open = 1;
    slot->t_open = 0;
    slot->t_connecting = 1;
    slot->last = time(NULL);
    slot->used = 1;
}

static void conn_close(tcp_conn_t *c)
{
    if (c->cfd >= 0) close(c->cfd);
    if (c->tfd >= 0) close(c->tfd);
    memset(c, 0, sizeof(*c));
}

static void conn_pump(rt_rule_t *r, tcp_conn_t *c, int revents)
{
    uint8_t buf[RECV_BUF];
    ssize_t n;

    if (c->t_connecting && (revents & POLLOUT)) {
        int err = 0;
        socklen_t el = sizeof(err);
        getsockopt(c->tfd, SOL_SOCKET, SO_ERROR, &err, &el);
        if (err) { conn_close(c); return; }
        c->t_connecting = 0;
        c->t_open = 1;
    }
    if (revents & POLLIN) {
        if (c->c_open && c->t_open) {
            n = recv(c->cfd, buf, sizeof(buf), 0);
            if (n > 0) {
                if (send(c->tfd, buf, (size_t)n, 0) > 0) r->bout += (uint64_t)n;
            } else if (n == 0 || (n < 0 && errno != EAGAIN && errno != EWOULDBLOCK)) {
                c->c_open = 0;
            }
        }
    }
    if (revents & POLLIN) {
        /* target side read is handled via separate poll entries below */
    }
    if (!c->c_open && !c->t_connecting) conn_close(c);
}

static void conn_pump_target(rt_rule_t *r, tcp_conn_t *c)
{
    uint8_t buf[RECV_BUF];
    ssize_t n;
    if (!c->used || c->t_connecting) return;
    n = recv(c->tfd, buf, sizeof(buf), 0);
    if (n > 0) {
        if (send(c->cfd, buf, (size_t)n, 0) > 0) r->bin += (uint64_t)n;
        c->last = time(NULL);
    } else if (n == 0 || (n < 0 && errno != EAGAIN && errno != EWOULDBLOCK)) {
        conn_close(c);
    }
}

/* ---------------- main loop ---------------- */

static void on_signal(int sig)
{
    (void)sig;
    if (sig == SIGHUP) g_reload = 1;
    else g_running = 0;
}

int main(int argc, char **argv)
{
    int opt;

    while ((opt = getopt(argc, argv, "fdc:")) != -1) {
        switch (opt) {
        case 'f': break;                    /* foreground is the default */
        case 'd': g_debug = 1; break;
        case 'c': g_conf_path = optarg; break;
        default:
            fprintf(stderr, "usage: %s [-d] [-c config]\n", argv[0]);
            return 1;
        }
    }
    g_status_path = getenv("STUNPUNCH_STATUS");

    openlog("stunpunchd", LOG_PID, LOG_DAEMON);
    signal(SIGTERM, on_signal);
    signal(SIGINT, on_signal);
    signal(SIGHUP, on_signal);
    signal(SIGPIPE, SIG_IGN);
    srand((unsigned)time(NULL) ^ getpid());

    LOG("stunpunchd starting");

    time_t next_tick = 0, next_nat = 0;

    while (g_running) {
        if (g_reload) {
            g_reload = 0;
            rules_setup();
            next_tick = 0;
        }

        struct pollfd pfds[MAX_RULES * (1 + MAX_CLIENTS + MAX_CONNS * 2)];
        void *owners[sizeof(pfds) / sizeof(pfds[0])];
        int kinds[sizeof(pfds) / sizeof(pfds[0])];   /* 0=udp chan,1=cli tfd,2=lsn,3=conn cfd,4=conn tfd */
        int np = 0;
        time_t now = time(NULL);

        for (int i = 0; i < g_nrules; i++) {
            rt_rule_t *r = &g_rules[i];
            if (!r->cfg.proto && r->udp_fd >= 0) {
                pfds[np].fd = r->udp_fd; pfds[np].events = POLLIN; owners[np] = r; kinds[np++] = 0;
                for (int j = 0; j < MAX_CLIENTS; j++) {
                    udp_client_t *c = &r->clients[j];
                    if (!c->used) continue;
                    if (now - c->last > 120) { close(c->tfd); c->used = 0; continue; }
                    pfds[np].fd = c->tfd; pfds[np].events = POLLIN; owners[np] = c; kinds[np++] = 1;
                }
            } else if (r->cfg.proto && r->lsn_fd >= 0) {
                pfds[np].fd = r->lsn_fd; pfds[np].events = POLLIN; owners[np] = r; kinds[np++] = 2;
                for (int j = 0; j < MAX_CONNS; j++) {
                    tcp_conn_t *c = &r->conns[j];
                    if (!c->used) continue;
                    if (now - c->last > 600) { conn_close(c); continue; }
                    pfds[np].fd = c->cfd; pfds[np].events = POLLIN; owners[np] = c; kinds[np++] = 3;
                    pfds[np].fd = c->tfd;
                    pfds[np].events = POLLIN | (c->t_connecting ? POLLOUT : 0);
                    owners[np] = c; kinds[np++] = 4;
                }
            }
        }

        int timeout = (next_tick > now) ? (int)(next_tick - now) * 1000 : 500;
        int ready = poll(pfds, np, timeout > 0 ? timeout : 100);

        if (ready > 0) {
            for (int i = 0; i < np; i++) {
                if (!pfds[i].revents) continue;
                switch (kinds[i]) {
                case 0: udp_handle_read((rt_rule_t *)owners[i]); break;
                case 1: {
                    /* client slot -> find owning rule via slot search */
                    udp_client_t *c = (udp_client_t *)owners[i];
                    for (int k = 0; k < g_nrules; k++) {
                        rt_rule_t *r = &g_rules[k];
                        for (int j = 0; j < MAX_CLIENTS; j++)
                            if (&r->clients[j] == c) udp_handle_target(r, c);
                    }
                    break;
                }
                case 2: tcp_handle_accept((rt_rule_t *)owners[i]); break;
                case 3: {
                    tcp_conn_t *c = (tcp_conn_t *)owners[i];
                    for (int k = 0; k < g_nrules; k++) {
                        rt_rule_t *r = &g_rules[k];
                        for (int j = 0; j < MAX_CONNS; j++)
                            if (&r->conns[j] == c) conn_pump(r, c, pfds[i].revents);
                    }
                    break;
                }
                case 4: {
                    tcp_conn_t *c = (tcp_conn_t *)owners[i];
                    if (pfds[i].revents & POLLOUT) {
                        for (int k = 0; k < g_nrules; k++) {
                            rt_rule_t *r = &g_rules[k];
                            for (int j = 0; j < MAX_CONNS; j++)
                                if (&r->conns[j] == c) conn_pump(r, c, POLLOUT);
                        }
                    }
                    if (pfds[i].revents & POLLIN) {
                        for (int k = 0; k < g_nrules; k++) {
                            rt_rule_t *r = &g_rules[k];
                            for (int j = 0; j < MAX_CONNS; j++)
                                if (&r->conns[j] == c) conn_pump_target(r, c);
                        }
                    }
                    break;
                }
                }
            }
        }

        now = time(NULL);
        if (now >= next_tick) {
            for (int i = 0; i < g_nrules; i++) rule_keepalive(&g_rules[i]);
            status_write();
            next_tick = now + g_cfg.interval;
        }
        if (now >= next_nat) {
            if (g_cfg.enabled)
                g_nat = nat_detect(g_cfg.servers, g_cfg.nservers, NULL, NULL, NULL, NULL);
            next_nat = now + 600;
        }
    }

    LOG("stunpunchd stopping");
    for (int i = 0; i < g_nrules; i++) rule_close(&g_rules[i]);
    closelog();
    return 0;
}
