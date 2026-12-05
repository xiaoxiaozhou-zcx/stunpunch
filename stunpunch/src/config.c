/* SPDX-License-Identifier: GPL-3.0-or-later
 * stunpunch - UCI-format config parser.
 */
#define _GNU_SOURCE
#include "config.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>

static char *trim(char *s)
{
    char *e;
    while (*s && isspace((unsigned char)*s)) s++;
    e = s + strlen(s);
    while (e > s && isspace((unsigned char)e[-1])) *--e = '\0';
    return s;
}

/* strip surrounding quotes if present */
static void unquote(char *s)
{
    size_t n = strlen(s);
    if (n >= 2 && ((s[0] == '\'' && s[n-1] == '\'') || (s[0] == '"' && s[n-1] == '"'))) {
        memmove(s, s + 1, n - 2);
        s[n-2] = '\0';
    }
}

static void opt_str(char *dst, size_t dstlen, const char *val)
{
    snprintf(dst, dstlen, "%s", val);
}

int cfg_load(const char *path, stun_cfg_t *cfg)
{
    FILE *fp;
    char line[512];
    stun_rule_t *cur_rule = NULL;
    int in_global = 0;

    memset(cfg, 0, sizeof(*cfg));
    cfg->interval = 25;
    cfg->auto_firewall = 1;

    fp = fopen(path, "r");
    if (!fp) return -1;

    while (fgets(line, sizeof(line), fp)) {
        char *p = trim(line);
        char *key, *val;

        if (!*p || *p == '#') continue;

        if (!strncmp(p, "config ", 7)) {
            char *type = trim(p + 7);
            unquote(type);
            if (!strcmp(type, "global")) {
                in_global = 1;
                cur_rule = NULL;
            } else if (!strcmp(type, "rule")) {
                in_global = 0;
                if (cfg->nrules < MAX_RULES) {
                    cur_rule = &cfg->rules[cfg->nrules++];
                    memset(cur_rule, 0, sizeof(*cur_rule));
                    snprintf(cur_rule->name, sizeof(cur_rule->name), "rule%d", cfg->nrules);
                    cur_rule->proto = 0;
                    cur_rule->channel_port = 16666;
                    cur_rule->local_forward = 1;
                    cur_rule->check_enabled = 1;
                } else {
                    cur_rule = NULL;
                }
            } else {
                in_global = 0;
                cur_rule = NULL;
            }
            continue;
        }

        if (!strncmp(p, "option ", 7) || !strncmp(p, "list ", 5)) {
            int is_list = (p[0] == 'l');
            char *rest = p + (is_list ? 5 : 7);
            key = rest;
            val = rest;
            while (*val && !isspace((unsigned char)*val)) val++;
            if (!*val) continue;
            *val++ = '\0';
            val = trim(val);
            unquote(val);
            key = trim(key);

            if (is_list && in_global && !strcmp(key, "stun_server")) {
                if (cfg->nservers < STUN_MAX_SERVERS) {
                    stun_server_t *s = &cfg->servers[cfg->nservers];
                    if (stun_parse_server(val, s) == 0)
                        cfg->nservers++;
                }
                continue;
            }

            if (in_global) {
                if (!strcmp(key, "enabled"))         cfg->enabled = atoi(val);
                else if (!strcmp(key, "interval"))    { cfg->interval = atoi(val); if (cfg->interval < 5) cfg->interval = 5; }
                else if (!strcmp(key, "auto_firewall")) cfg->auto_firewall = atoi(val);
            } else if (cur_rule) {
                if (!strcmp(key, "name"))             opt_str(cur_rule->name, sizeof(cur_rule->name), val);
                else if (!strcmp(key, "proto"))       cur_rule->proto = (!strcmp(val, "tcp")) ? 1 : 0;
                else if (!strcmp(key, "channel_port")) cur_rule->channel_port = (uint16_t)atoi(val);
                else if (!strcmp(key, "local_forward")) cur_rule->local_forward = atoi(val);
                else if (!strcmp(key, "target_ip"))   opt_str(cur_rule->target_ip, sizeof(cur_rule->target_ip), val);
                else if (!strcmp(key, "target_port")) cur_rule->target_port = (uint16_t)atoi(val);
                else if (!strcmp(key, "bind_ip"))     opt_str(cur_rule->bind_ip, sizeof(cur_rule->bind_ip), val);
                else if (!strcmp(key, "bind_device")) opt_str(cur_rule->bind_device, sizeof(cur_rule->bind_device), val);
                else if (!strcmp(key, "check_enabled")) cur_rule->check_enabled = atoi(val);
                else if (!strcmp(key, "enabled"))     cur_rule->enabled = atoi(val);
            }
        }
    }
    fclose(fp);

    if (cfg->nservers == 0) {
        stun_parse_server("stun.miwifi.com:3478", &cfg->servers[0]);
        cfg->nservers = 1;
    }
    return 0;
}
