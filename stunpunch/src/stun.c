/* SPDX-License-Identifier: GPL-3.0-or-later
 * stunpunch - STUN client & NAT classification.
 */
#define _GNU_SOURCE
#include "stun.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <errno.h>
#include <fcntl.h>
#include <time.h>
#include <arpa/inet.h>
#include <netdb.h>
#include <net/if.h>
#include <sys/time.h>
#include <sys/types.h>

#define STUN_MAGIC          0x2112A442u
#define STUN_BINDING_REQ    0x0001
#define STUN_BINDING_RESP   0x0101
#define STUN_ATTR_MAPPED    0x0001
#define STUN_ATTR_CHANGE    0x0003
#define STUN_ATTR_XOR_MAPPED 0x0020
#define STUN_CHANGE_IP      0x04
#define STUN_CHANGE_PORT    0x02

/* ---------------- helpers ---------------- */

int stun_parse_server(const char *s, stun_server_t *out)
{
    const char *colon;
    if (!s || !*s || !out) return -1;
    memset(out, 0, sizeof(*out));
    colon = strrchr(s, ':');
    if (colon && colon != s && strspn(colon + 1, "0123456789") == strlen(colon + 1)) {
        size_t hlen = (size_t)(colon - s);
        if (hlen >= STUN_MAX_HOST) return -1;
        memcpy(out->host, s, hlen);
        out->port = (uint16_t)atoi(colon + 1);
    } else {
        if (strlen(s) >= STUN_MAX_HOST) return -1;
        strcpy(out->host, s);
        out->port = STUN_DEFAULT_PORT;
    }
    return out->port ? 0 : -1;
}

int addr_to_str(const struct sockaddr_storage *ss, char *buf, size_t buflen)
{
    char ip[INET6_ADDRSTRLEN] = "?";
    uint16_t port = 0;
    if (ss->ss_family == AF_INET) {
        const struct sockaddr_in *s = (const struct sockaddr_in *)ss;
        inet_ntop(AF_INET, &s->sin_addr, ip, sizeof(ip));
        port = ntohs(s->sin_port);
    } else if (ss->ss_family == AF_INET6) {
        const struct sockaddr_in6 *s = (const struct sockaddr_in6 *)ss;
        inet_ntop(AF_INET6, &s->sin6_addr, ip, sizeof(ip));
        port = ntohs(s->sin6_port);
    }
    snprintf(buf, buflen, "%s:%u", ip, port);
    return 0;
}

const char *nat_type_name(nat_type_t t)
{
    switch (t) {
    case NAT_UDP_BLOCKED: return "UDP 被拦截";
    case NAT_FULL_CONE:   return "完全锥形 NAT (Full Cone)";
    case NAT_CONE:        return "锥形 NAT (Cone)";
    case NAT_SYMMETRIC:   return "对称型 NAT (Symmetric)";
    default:              return "未知";
    }
}

const char *nat_type_name_en(nat_type_t t)
{
    switch (t) {
    case NAT_UDP_BLOCKED: return "UDP blocked";
    case NAT_FULL_CONE:   return "Full Cone NAT";
    case NAT_CONE:        return "Cone NAT";
    case NAT_SYMMETRIC:   return "Symmetric NAT";
    default:              return "Unknown";
    }
}

/* build a 20-byte Binding Request; returns total length */
size_t stun_build_request(uint8_t *buf, uint8_t change_flags)
{
    uint32_t magic = htonl(STUN_MAGIC);
    memset(buf, 0, 20);
    buf[0] = STUN_BINDING_REQ >> 8;
    buf[1] = STUN_BINDING_REQ & 0xff;
    if (change_flags) {
        buf[2] = 0; buf[3] = 4;                 /* attr length */
        memcpy(buf + 4, &magic, 4);
        /* random transaction id */
        for (int i = 8; i < 20; i++) buf[i] = (uint8_t)(rand() & 0xff);
        /* append CHANGE-REQUEST attr (4 bytes value) */
        buf[20] = 0; buf[21] = 0x03;
        buf[22] = 0; buf[23] = 4;
        buf[24] = 0; buf[25] = 0; buf[26] = 0; buf[27] = change_flags;
        return 28;
    }
    memcpy(buf + 4, &magic, 4);
    for (int i = 8; i < 20; i++) buf[i] = (uint8_t)(rand() & 0xff);
    return 20;
}

int is_stun_response(const uint8_t *buf, size_t len)
{
    uint32_t magic;
    if (len < 20) return 0;
    if (((buf[0] << 8) | buf[1]) != STUN_BINDING_RESP) return 0;
    memcpy(&magic, buf + 4, 4);
    return ntohl(magic) == STUN_MAGIC;
}

/* parse XOR-MAPPED-ADDRESS (or legacy MAPPED-ADDRESS) */
int stun_parse_response(const uint8_t *msg, size_t len,
                        struct sockaddr_storage *out, socklen_t *outlen)
{
    size_t off = 20;
    if (len < 20) return -1;
    while (off + 4 <= len) {
        uint16_t atype = (msg[off] << 8) | msg[off + 1];
        uint16_t alen  = (msg[off + 2] << 8) | msg[off + 3];
        const uint8_t *v = msg + off + 4;
        if (off + 4 + alen > len) break;
        if ((atype == STUN_ATTR_XOR_MAPPED || atype == STUN_ATTR_MAPPED) && alen >= 8) {
            uint16_t fam = v[1];
            uint16_t port = (v[2] << 8) | v[3];
            if (atype == STUN_ATTR_XOR_MAPPED) port ^= (STUN_MAGIC >> 16);
            if (fam == 0x01 && alen >= 8) {
                struct sockaddr_in sin;
                uint32_t addr;
                memset(&sin, 0, sizeof(sin));
                memcpy(&addr, v + 4, 4);
                if (atype == STUN_ATTR_XOR_MAPPED) addr ^= htonl(STUN_MAGIC);
                sin.sin_family = AF_INET;
                sin.sin_port = htons(port);
                sin.sin_addr.s_addr = addr;
                memset(out, 0, sizeof(*out));
                memcpy(out, &sin, sizeof(sin));
                *outlen = sizeof(sin);
                return 0;
            }
        }
        off += 4 + ((alen + 3) & ~3);   /* 32-bit padding */
    }
    return -1;
}

static int resolve4(const stun_server_t *srv, struct sockaddr_in *sin)
{
    struct addrinfo hints, *res = NULL;
    char portstr[8];
    memset(&hints, 0, sizeof(hints));
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_DGRAM;
    snprintf(portstr, sizeof(portstr), "%u", srv->port);
    if (getaddrinfo(srv->host, portstr, &hints, &res) != 0 || !res) return -1;
    memcpy(sin, res->ai_addr, sizeof(*sin));
    freeaddrinfo(res);
    return 0;
}

int stun_udp_socket(const char *bind_ip, const char *bind_dev, uint16_t bind_port)
{
    int fd, one = 1;
    struct sockaddr_in sin;

    fd = socket(AF_INET, SOCK_DGRAM, 0);
    if (fd < 0) return -1;
    setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &one, sizeof(one));
    if (bind_dev && *bind_dev) {
        if (setsockopt(fd, SOL_SOCKET, SO_BINDTODEVICE, bind_dev, strlen(bind_dev) + 1) < 0) {
            close(fd); return -1;
        }
    }
    if ((bind_ip && *bind_ip) || bind_port) {
        memset(&sin, 0, sizeof(sin));
        sin.sin_family = AF_INET;
        sin.sin_port = htons(bind_port);
        if (bind_ip && *bind_ip && inet_pton(AF_INET, bind_ip, &sin.sin_addr) != 1) {
            close(fd); return -1;
        }
        if (bind(fd, (struct sockaddr *)&sin, sizeof(sin)) < 0) {
            close(fd); return -1;
        }
    }
    return fd;
}

int stun_binding_udp_fd(int fd, const stun_server_t *srv, int timeout_ms,
                        struct sockaddr_storage *mapped, socklen_t *mapped_len)
{
    struct sockaddr_in dst;
    struct timeval tv;
    uint8_t req[32], resp[512];
    size_t rlen;
    ssize_t n;

    if (resolve4(srv, &dst) < 0) return -1;
    rlen = stun_build_request(req, 0);

    tv.tv_sec = timeout_ms / 1000;
    tv.tv_usec = (timeout_ms % 1000) * 1000;
    setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
    setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));

    for (int attempt = 0; attempt < 2; attempt++) {
        if (sendto(fd, req, rlen, 0, (struct sockaddr *)&dst, sizeof(dst)) < 0)
            continue;
        n = recv(fd, resp, sizeof(resp), 0);
        if (n >= 20 && is_stun_response(resp, (size_t)n))
            return stun_parse_response(resp, (size_t)n, mapped, mapped_len);
    }
    return -1;
}

int stun_binding_udp(const stun_server_t *srv, const char *bind_ip,
                     const char *bind_dev, uint16_t bind_port, int timeout_ms,
                     struct sockaddr_storage *mapped, socklen_t *mapped_len)
{
    int fd = stun_udp_socket(bind_ip, bind_dev, bind_port);
    int rc;
    if (fd < 0) return -1;
    rc = stun_binding_udp_fd(fd, srv, timeout_ms, mapped, mapped_len);
    close(fd);
    return rc;
}

int stun_binding_tcp(const stun_server_t *srv, const char *bind_ip,
                     const char *bind_dev, uint16_t bind_port, int timeout_ms,
                     struct sockaddr_storage *mapped, socklen_t *mapped_len)
{
    int fd, rc = -1, one = 1;
    struct sockaddr_in dst, bsin;
    struct timeval tv;
    uint8_t req[32], resp[512], hdr[2];
    size_t rlen;
    ssize_t n;
    size_t got = 0, need = 0;

    if (resolve4(srv, &dst) < 0) return -1;
    fd = socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0) return -1;
    setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &one, sizeof(one));
    if (bind_dev && *bind_dev)
        setsockopt(fd, SOL_SOCKET, SO_BINDTODEVICE, bind_dev, strlen(bind_dev) + 1);

    if ((bind_ip && *bind_ip) || bind_port) {
        memset(&bsin, 0, sizeof(bsin));
        bsin.sin_family = AF_INET;
        bsin.sin_port = htons(bind_port);
        if (bind_ip && *bind_ip) inet_pton(AF_INET, bind_ip, &bsin.sin_addr);
        if (bind(fd, (struct sockaddr *)&bsin, sizeof(bsin)) < 0) goto out;
    }

    tv.tv_sec = timeout_ms / 1000;
    tv.tv_usec = (timeout_ms % 1000) * 1000;
    setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
    setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));
    if (connect(fd, (struct sockaddr *)&dst, sizeof(dst)) < 0) goto out;

    rlen = stun_build_request(req, 0);
    hdr[0] = (uint8_t)(rlen >> 8);
    hdr[1] = (uint8_t)(rlen & 0xff);
    if (write(fd, hdr, 2) != 2) goto out;
    if (write(fd, req, rlen) != (ssize_t)rlen) goto out;

    /* read 2-byte length then body (RFC 4571) */
    if (read(fd, hdr, 2) != 2) goto out;
    need = ((size_t)hdr[0] << 8) | hdr[1];
    if (need > sizeof(resp)) goto out;
    while (got < need) {
        n = read(fd, resp + got, need - got);
        if (n <= 0) goto out;
        got += (size_t)n;
    }
    if (is_stun_response(resp, need))
        rc = stun_parse_response(resp, need, mapped, mapped_len);
out:
    close(fd);
    return rc;
}

/* ---------------- NAT classification ---------------- */

nat_type_t nat_detect(const stun_server_t *servers, int nsrv,
                      const char *bind_ip, const char *bind_dev,
                      struct sockaddr_storage *mapped, socklen_t *mapped_len)
{
    struct sockaddr_storage m1, m2;
    socklen_t l1 = sizeof(m1), l2 = sizeof(m2);
    char a[64], b[64];

    if (nsrv < 1) return NAT_UNKNOWN;

    /* Test I: basic binding -> reachability + first mapping */
    if (stun_binding_udp(servers, bind_ip, bind_dev, 0, 2000, &m1, &l1) < 0)
        return NAT_UDP_BLOCKED;
    if (mapped) {
        memset(mapped, 0, sizeof(*mapped));
        memcpy(mapped, &m1, l1);
        *mapped_len = l1;
    }

    /* Test II (optional): CHANGE-REQUEST both ip+port.
     * Reply => full cone behind mapping. Timeout => restricted-ish. */
    nat_type_t cone = NAT_CONE;
    {
        int fd = stun_udp_socket(bind_ip, bind_dev, 0);
        if (fd >= 0) {
            struct sockaddr_in dst;
            struct timeval tv = { .tv_sec = 1, .tv_usec = 500000 };
            uint8_t req[32], resp[512];
            size_t rlen = stun_build_request(req, STUN_CHANGE_IP | STUN_CHANGE_PORT);
            if (resolve4(servers, &dst) == 0) {
                setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
                if (sendto(fd, req, rlen, 0, (struct sockaddr *)&dst, sizeof(dst)) > 0) {
                    ssize_t n = recv(fd, resp, sizeof(resp), 0);
                    if (n >= 20 && is_stun_response(resp, (size_t)n))
                        cone = NAT_FULL_CONE;  /* server honored CHANGE-REQUEST */
                }
            }
            close(fd);
        }
    }

    /* Test III: same server family, different server -> mapping stability */
    if (nsrv >= 2) {
        if (stun_binding_udp(servers + 1, bind_ip, bind_dev, 0, 2000, &m2, &l2) == 0) {
            addr_to_str(&m1, a, sizeof(a));
            addr_to_str(&m2, b, sizeof(b));
            if (strcmp(a, b) != 0)
                return NAT_SYMMETRIC;   /* endpoint-dependent mapping */
        }
    }
    return cone;
}
