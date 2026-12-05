/* SPDX-License-Identifier: GPL-3.0-or-later
 * stunpunch - UCI-format config parser (self-contained, no libuci).
 */
#ifndef STUNPUNCH_CONFIG_H
#define STUNPUNCH_CONFIG_H

#include "stun.h"

#define MAX_RULES 32

typedef struct {
    int      enabled;
    char     name[64];
    int      proto;            /* 0 = udp, 1 = tcp */
    uint16_t channel_port;     /* 穿透通道本地端口 */
    int      local_forward;    /* 内置端口转发 */
    char     target_ip[64];
    uint16_t target_port;
    char     bind_ip[64];      /* 多拨：指定源 IP */
    char     bind_device[32];  /* 多拨：指定网卡 */
    int      check_enabled;
} stun_rule_t;

typedef struct {
    int          enabled;
    stun_server_t servers[STUN_MAX_SERVERS];
    int          nservers;
    int          interval;
    int          auto_firewall;
    stun_rule_t  rules[MAX_RULES];
    int          nrules;
} stun_cfg_t;

/* Parse an OpenWrt UCI config file. Returns 0 on success. */
int cfg_load(const char *path, stun_cfg_t *cfg);

#endif
