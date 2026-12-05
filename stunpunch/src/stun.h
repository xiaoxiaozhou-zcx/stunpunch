/* SPDX-License-Identifier: GPL-3.0-or-later
 * stunpunch - STUN-based NAT traversal daemon for OpenWrt/ImmortalWrt
 * STUN client + NAT classification (RFC 5389 / RFC 3489 simplified).
 */
#ifndef STUNPUNCH_STUN_H
#define STUNPUNCH_STUN_H

#include <stdint.h>
#include <sys/socket.h>
#include <netinet/in.h>

#define STUN_DEFAULT_PORT   3478
#define STUN_MAX_SERVERS    4
#define STUN_MAX_HOST       128

typedef struct {
    char     host[STUN_MAX_HOST];
    uint16_t port;
} stun_server_t;

typedef enum {
    NAT_UNKNOWN = 0,
    NAT_UDP_BLOCKED,   /* UDP blocked by ISP/firewall            */
    NAT_FULL_CONE,     /* full cone, punchable                   */
    NAT_CONE,          /* (port-)restricted cone, punchable      */
    NAT_SYMMETRIC      /* symmetric, usually NOT punchable       */
} nat_type_t;

/* "host:port" or "host" (default port 3478). Returns 0 on success. */
int  stun_parse_server(const char *s, stun_server_t *out);

/* Bind a UDP socket the way a punch channel requires.
 * bind_ip/bind_dev may be NULL/""; bind_port 0 = ephemeral.
 * Returns fd (>=0) or -1. */
int  stun_udp_socket(const char *bind_ip, const char *bind_dev, uint16_t bind_port);

/* STUN Binding over UDP using an existing socket (keeps the NAT mapping).
 * Fills *mapped with the external address. Returns 0 on success. */
int  stun_binding_udp_fd(int fd, const stun_server_t *srv, int timeout_ms,
                         struct sockaddr_storage *mapped, socklen_t *mapped_len);

/* Standalone STUN Binding over UDP (opens its own socket). */
int  stun_binding_udp(const stun_server_t *srv, const char *bind_ip,
                      const char *bind_dev, uint16_t bind_port, int timeout_ms,
                      struct sockaddr_storage *mapped, socklen_t *mapped_len);

/* STUN Binding over TCP (RFC 4571 framing). Returns 0 on success. */
int  stun_binding_tcp(const stun_server_t *srv, const char *bind_ip,
                      const char *bind_dev, uint16_t bind_port, int timeout_ms,
                      struct sockaddr_storage *mapped, socklen_t *mapped_len);

/* Detect NAT class. mapped receives the external address seen via servers[0].
 * Needs >= 1 server; refinement with 2+ servers. */
nat_type_t nat_detect(const stun_server_t *servers, int nsrv,
                      const char *bind_ip, const char *bind_dev,
                      struct sockaddr_storage *mapped, socklen_t *mapped_len);

const char *nat_type_name(nat_type_t t);      /* zh */
const char *nat_type_name_en(nat_type_t t);   /* en */
int  addr_to_str(const struct sockaddr_storage *ss, char *buf, size_t buflen); /* "a.b.c.d:port" */
int  is_stun_response(const uint8_t *buf, size_t len);
/* Build a Binding Request. Returns total length (20, or 28 with CHANGE-REQUEST). */
size_t stun_build_request(uint8_t *buf, uint8_t change_flags);
/* Extract XOR-MAPPED-ADDRESS from a Binding Response. 0 on success. */
int  stun_parse_response(const uint8_t *buf, size_t len,
                         struct sockaddr_storage *out, socklen_t *outlen);

#endif /* STUNPUNCH_STUN_H */
