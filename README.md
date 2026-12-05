# stunpunch — ImmortalWrt/OpenWrt STUN 内网穿透

[English](#english) · 简体中文

在路由器上实现 **STUN 内网穿透**：通过 STUN 保活 NAT 映射，把「公网 IP:端口」稳定地暴露出来，并把流量转发到内网服务（NAS、监控、Web、WireGuard 等）。纯 C 实现，单二进制守护进程 + LuCI 界面，体积极小。

> ⚠️ **原理与限制**：STUN 穿透只对 **锥形 NAT（Cone NAT）** 有效；对称型 NAT（Symmetric）下无法穿透。插件会自动检测 NAT 类型并在状态页明确提示。TCP 通道为实验性功能。

## 功能

- 🔍 STUN Binding 获取公网映射 `IP:Port`，多服务器自动故障转移，并记住上次成功的服务器优先使用；只有真正拿到映射端口才算成功
- 🔁 TCP 保活拿不到端口时立即换下一台服务器，全部失败后才退避重试
- ⏱️ 自动保活：分别探测 UDP/TCP 映射空闲存活时间，启动先用 10 秒，测得后调到安全间隔（10–120 秒，取存活时间的 1/3）
- 🧾 设置页单独列出本机成功验证过 STUN over TCP 的服务器
- 🧭 NAT 类型检测：全锥形 / 受限锥形 / 对称型 / 无 NAT / 阻断
- 🕳️ UDP 穿透通道：保活 + 内置转发（可按外部对端并发）
- 🕳️ TCP 穿透通道（实验性）：`SO_REUSEPORT` 同端口监听 + 保活连接
- 🔌 上游 UPnP 端口映射：可选的 UPnP IGD 客户端，直接向上级光猫/路由器申请 `外部端口 → 本机通道端口`，适合二级 NAT 后的 TCP 服务
- 🧱 防火墙自动放行：通过 UCI 写入 `firewall` 规则，`fw4 reload` 后依然存在，停服自动清除
- 📊 LuCI 三页：状态（运行/内存/连接/流量 + 网络地址 + UPnP 映射/日志/一键检测）、穿透规则、全局设置
- 🌐 中英双语
- 🧩 多拨/多线路：可按规则绑定源 IP 或网卡
- 🩺 掉线重试、日志轮转、procd 守护；系统日志只保留启动/停止、错误和映射变化，连接明细只写 `log_file`

## 目录结构

```
stunpunch/
├── stunpunch/                    # 守护进程包
│   ├── Makefile
│   ├── files/stunpunch.config    # UCI 默认配置
│   ├── files/stunpunch.init      # procd + 配置生成 + 防火墙
│   └── src/stunpunch.c           # 全部逻辑（STUN / NAT 检测 / 保活 / 转发 / 状态）
├── luci-app-stunpunch/           # LuCI 界面包
│   ├── htdocs/.../view/stunpunch/{status,rules,settings}.js
│   ├── root/usr/share/luci/menu.d, root/usr/share/rpcd/acl.d
│   └── po/zh_Hans/
├── tests/                        # 本地闭环测试（mock STUN + echo）
└── .github/workflows/build.yml   # 多架构 SDK 编译 + 发布
```

## 安装

从 [Releases](../../releases) 下载对应架构的 apk（25.12 起为 apk 包管理）：

```sh
apk add --allow-untrusted ./stunpunch-*.apk ./luci-app-stunpunch-*.apk
```

升级：`apk add --allow-untrusted --upgrade ./stunpunch-*.apk`。卸载前建议先在 LuCI 里停服，自动清除防火墙规则。

### 从源码编译（ImmortalWrt 25.12.0）

```sh
# 宿主依赖：gawk rsync file libncurses-dev build-essential zstd
# 1. 下载对应架构 SDK（这里以 aarch64 为例）
wget https://downloads.immortalwrt.org/releases/25.12.0/targets/armsr/armv8/immortalwrt-sdk-25.12.0-armsr-armv8_gcc-14.3.0_musl.Linux-x86_64.tar.zst
tar --zstd -xf immortalwrt-sdk-*.tar.zst && cd immortalwrt-sdk-*

# 2. 放包 + 装 feed
ln -s /path/to/stunpunch/stunpunch package/stunpunch
ln -s /path/to/stunpunch/luci-app-stunpunch package/luci-app-stunpunch
./scripts/feeds update -a && ./scripts/feeds install -a -p luci
echo 'CONFIG_PACKAGE_stunpunch=y' >> .config
echo 'CONFIG_PACKAGE_luci-app-stunpunch=y' >> .config
make defconfig

# 3. 编译
make package/stunpunch/compile package/luci-app-stunpunch/compile V=s
```

产物在 `bin/packages/<arch>/<feed>/`（`.apk`）。

### 本地跑测试（不需要路由器）

```sh
bash tests/test_e2e.sh
bash tests/test_upnp.sh
```

`test_e2e.sh` 在回环地址上起 mock STUN 和 echo 服务，覆盖 NAT 类型判断、故障转移、UDP/TCP 转发、只保活不转发、状态与流量统计，共 13 项；`test_upnp.sh` 用 mock IGD 验证 SSDP 发现、`AddPortMapping` 和状态页的 UPnP 外部地址。

## 使用

1. LuCI → 服务 → **STUN Punch** → 设置：启用，填写 STUN 服务器（`host:port`，支持一次粘贴多个，换行/空格/逗号分隔；至少两个才能识别对称型）
2. 穿透规则：添加规则，选择 UDP/TCP、通道端口（建议 >10240）、内网目标地址与端口；如果这条线路在上级光猫/路由器后面，勾选 **向上游 UPnP 申请端口映射**，并选择能到达上级的接口（例如 WAN2 对应的 `lan4`）
3. 状态页查看探测到的 **公网地址**、NAT 类型和 **UPnP 映射状态**；UPnP 成功时表格会显示 `UPnP` 来源和外部 `IP:端口`
4. 常见玩法：暴露 WireGuard 的 UDP 端口做 P2P 组网；暴露 NAS 的 Web/管理端口；二级 NAT 后没有 STUN over TCP 时，用上游 UPnP 映射 TCP 端口

### 配置文件（由 init 脚本从 UCI 生成）

`/var/run/stunpunch/stunpunch.conf`：

```
stun_server 1.2.3.4 3478
stun_server stun.example.com 3478
interval 25
auto_keepalive 1
nat_interval 1800
max_peers 16
max_conns 8
status_file /var/run/stunpunch/status.json
priority_file /etc/stunpunch/priority
log_file /var/log/stunpunch.log
rule nas udp 20000 192.168.1.100 5000 1 - - 0 -
rule nas-tcp tcp 26800 192.168.5.30 5666 1 - lan4 1 26800
```

`priority_file` 保存最近成功应答的 STUN 服务器顺序：下次启动/重载时这些服务器排在前面，失败过的服务器不会从配置里删除。成功完成 STUN over TCP 的服务器会在行尾多一个 `tcp` 标记，设置页据此单独列出本机验证过的 TCP STUN 服务器（不做实时探测）。TCP 保活只有在响应里拿到映射端口才算成功；拿不到端口会立即按顺序换下一台，整圈都失败后才等待 30 秒再重试。

`log_file` 保存全部日志，超过 512 KiB 轮转为 `.old`；系统日志（`logread`）只写启动/停止、错误、NAT 类型、映射变化和自动保活结果，连接明细与 STUN 服务器探测只留在 `log_file`。

`auto_keepalive 1` 时，守护进程用专用 UDP/TCP 探测 socket 分别测量映射空闲存活时间：启动先让正式规则用 10 秒保活，探测按 10→20→40→80→160→300 秒递增，找到失效点后用最后存活时间的 1/3 作为正式间隔，并限制在 10–120 秒。探测 socket 不承载正式流量，不会中断穿透；每 6 小时重新测一次。关闭自动保活时才使用手动 `interval`。

`rule` 一行：`rule <名称> <udp|tcp> <监听端口> <目标地址> <目标端口> <是否转发> <绑定源IP|-> <绑定网卡|-> <UPnP 1|0> <外部端口|->`

### 命令行

```sh
stunpunchd -c /var/run/stunpunch/stunpunch.conf     # 前台运行
stunpunchd -c ... --nat-test                        # 只检测 NAT 类型
stunpunchd -c ... --nat-test --json                 # 机器可读
```

## 工作原理

1. 在通道端口上绑定 UDP socket（或 TCP 监听 + 保活连接），定期向 STUN 服务器发 Binding 请求；
2. 用 XOR-MAPPED-ADDRESS 得到公网 `IP:端口`，刷新 NAT 映射存活时间；
3. 同一 socket 向第二个服务器探测：映射一致 → 锥形（可穿透）；不一致 → 对称型（放弃）；
4. 再用 `CHANGE-REQUEST` 请求服务器换 IP/端口回包，能收到 → 全锥形；
5. 外部数据到达通道端口：UDP 按来源地址建 peer socket 转发到内网目标；TCP 接受连接后与目标建连并双向转发；
6. fw4 的 input 链看到的是 NAT 转换后的**本地通道端口**，所以自动放行规则针对通道端口，而不是 STUN 探测到的外部端口。

## NAT 兼容性

| NAT 类型 | UDP 穿透 | TCP 穿透 |
|---|---|---|
| 无 NAT / 全锥形 | ✅ | ✅ |
| 受限 / 端口受限锥形 | ✅（外部需先发包或由服务端发起） | ⚠️ 实验性 |
| 对称型 | ❌ | ❌ |

## FAQ

**Q: 状态页显示对称型 NAT？** 换网络（公网 IP / IPv6）或向运营商申请公网地址；STUN 打洞对对称型无效。

**Q: 公网端口会变吗？** 锥形 NAT 下保活不断则端口稳定；重拨/断电后可能变化，状态页实时刷新。

**Q: 防火墙规则残留？** 规则以 `stunpunch_<端口>_<协议>` 命名写入 `/etc/config/firewall`，停服或下次启动都会先清理；也可以在“设置”里关闭自动放行自己管理。

**Q: 老固件（iptables/fw3）能用吗？** 自动放行是写 UCI 规则交给 **fw4（nftables）** 执行的，25.12 默认就是 fw4；fw3/iptables 环境不会自动放行，需要自己开放通道端口。

**Q: TCP 规则的状态页为什么有时不显示公网端口？** TCP 映射只能通过一条从同一本地端口出站的保活连接，向 **支持 STUN over TCP** 的服务器查询才能学到。多数公共 STUN（miwifi、cloudflare 等）只开 UDP；列表里没有任何支持 TCP 的服务器时，外网端口就是未知的，此时不会拿本地监听端口冒充。加一台支持 TCP 3478 的 STUN 后，状态页会显示真实的外部端口。NAT 类型为“无 NAT（公网直出）”时外部端口就是本地端口，可以直接显示。另一种办法是勾选“向上游 UPnP 申请端口映射”，由上级 IGD 返回确定的 `外部IP:端口`。

**Q: 上游 UPnP 映射失败怎么办？** 先确认上级光猫/路由器本身已开启 UPnP（本插件是客户端，不能替它打开开关），并且规则里选择了能到达上级的接口（如 `lan4`）。状态页的 UPnP 列会显示 `probing` / `error` 和错误原因；如果上级没有 IGD 或禁用了 SSDP/1900，插件无法发现它。此时 TCP 在二级 NAT 后没有可行的打洞路径，建议让运营商改桥接或使用 WAN1 的公网入口。

**Q: 为什么 TCP 是实验性？** TCP 打洞依赖 NAT 对出站连接的映射保持与 `SO_REUSEPORT` 行为，不同固件差异较大，且需要保活连接持续存在；没有 TCP STUN 服务器时也学不到外部端口。

## 协议

GPL-3.0-or-later。本项目为独立 C 实现，未复用其他项目的代码。

---

# English

**stunpunch** brings *STUN NAT traversal* to ImmortalWrt/OpenWrt: it keeps a NAT mapping alive through STUN, learns the external `IP:Port`, and relays traffic to a LAN service. A tiny C daemon plus a LuCI UI.

> Works behind **cone NAT** only; symmetric NAT is detected and reported. TCP punching is experimental.

## Features

- STUN Binding external address discovery with server failover
- NAT classification: full cone / restricted cone / symmetric / no NAT / blocked
- UDP channel: keepalive plus built-in relay with per-peer sockets
- TCP channel (experimental): `SO_REUSEPORT` listener plus a hold connection
- Optional upstream **UPnP IGD client**: asks the upstream optical modem/router for an external-port mapping, useful for TCP services behind a second NAT
- Automatic firewall rules through UCI, executed by **fw4 (nftables)**, surviving `fw4 reload` and removed on stop
- LuCI: status dashboard (runtime, memory, connections, traffic, addresses, UPnP state), rules, settings
- Per-rule source IP / interface binding for multi-WAN setups
- procd supervision, log rotation, retry on failure; syslog keeps only startup/shutdown, errors and mapping changes, while per-connection details stay in `log_file`

## Build & test

Use the ImmortalWrt 25.12.0 SDK for your target, link both package directories into `package/`, install the luci feed, then:

```sh
make package/stunpunch/compile package/luci-app-stunpunch/compile
```

Host-side end-to-end tests need only `gcc` and `python3`:

```sh
bash tests/test_e2e.sh
bash tests/test_upnp.sh
```

The first test uses a mock STUN server and echo services; the second uses a mock UPnP IGD to verify SSDP discovery, `AddPortMapping`, and the reported external address.

## How it works

The daemon binds the channel port, refreshes the mapping with STUN Binding requests, compares mappings from two servers to detect symmetric NAT, and uses `CHANGE-REQUEST` for the full-cone test. Inbound traffic on the channel port is relayed to the configured LAN target. Firewall rules are applied to the local channel port, because fw4 evaluates the input chain after NAT translation.
