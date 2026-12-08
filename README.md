# stunpunch — ImmortalWrt/OpenWrt STUN 内网穿透

[English](#english) · 简体中文

在路由器上实现 **STUN 内网穿透**：通过 STUN 保活 NAT 映射，把「公网 IP:端口」稳定地暴露出来，并把流量转发到内网服务（NAS、监控、Web、WireGuard 等）。纯 C 实现，**一个包、一个二进制、一个服务、一个 UCI 配置**，内置反向代理 / TXT 输出 / DDNS / ACME 证书 / 端口转发，体积极小。

> ⚠️ **原理与限制**：STUN 穿透只对 **锥形 NAT（Cone NAT）** 有效；对称型 NAT（Symmetric）下无法穿透。插件会自动检测 NAT 类型并在 **STUN 穿透规则** 页明确提示。TCP 通道为实验性功能。

## 功能

- 🔍 STUN Binding 获取公网映射 `IP:Port`，多服务器自动故障转移，并记住上次成功的服务器优先使用；只有真正拿到映射端口才算成功
- 🔁 TCP 保活拿不到端口时立即换下一台服务器，全部失败后才退避重试
- ⏱️ 自动保活：分别探测 UDP/TCP 映射空闲存活时间，启动时先按手动间隔保活；**只有探测结果大于手动值时才会自动上调**，探测值较小时保留手动值作为下限（自动值上限 120 秒）
- 🧾 设置页单独列出本机成功验证过 STUN over TCP 的服务器
- 🧭 NAT 类型检测：全锥形 / 受限锥形 / 对称型 / 无 NAT / 阻断
- 🕳️ UDP 穿透通道：保活 + 内置转发（可按外部对端并发）
- 🕳️ TCP 穿透通道（实验性）：`SO_REUSEPORT` 同端口监听 + 保活连接
- 🔌 上游 UPnP 端口映射：可选的 UPnP IGD 客户端，直接向上级光猫/路由器申请 `外部端口 → 本机通道端口`，适合二级 NAT 后的 TCP 服务
- 🧱 防火墙自动放行：通过 UCI 写入 `firewall` 规则，`fw4 reload` 后依然存在，停服自动清除
- ⚡ 内核 DNAT 快路径：默认开启，按规则把本地通道端口直接 DNAT 到内网目标，daemon 只保留 STUN/保活；按整个 WAN 防火墙区域匹配，不需要绑定接口
- 🌐 内置边缘网关：HTTP/HTTPS/WebSocket 反向代理、**纯文本 TXT** 输出、DDNS、ACME 证书、IPv4/IPv6 端口转发；与 STUN 主程序编译进同一个 `stunpunchd` 进程，不再需要独立代理包
- 📊 LuCI 统一菜单：设置、STUN 穿透规则、反向代理、端口转发、动态域名、SSL 证书；“设置”作为第一页
- 🧭 “设置”页分为 **STUN 核心设置**、**边缘网关设置**、**服务状态** 三个独立标签页，切换时只显示当前分区；运行状态与资源占用统一收在“服务状态”，本机验证过的 TCP STUN 服务器固定放在核心设置末尾
- 🎯 首次安装默认写入 13 台 STUN 服务器；已有 `/etc/config/stunpunch` 时升级不会覆盖，继续以用户手动填写的列表为准
- ➕ STUN 穿透规则采用与其他服务一致的表格 + “添加穿透规则”弹窗编辑方式，通道端口留空时保存后自动分配；NAT 类型、公网地址与实时映射都在同一页显示
- 🌐 中英双语
- 🧩 多拨/多线路：可按规则绑定源 IP 或网卡
- 🩺 掉线重试、日志轮转、procd 守护；系统日志只保留启动/停止、错误和映射变化，连接明细只写 `log_file`

## 目录结构

```
stunpunch/
├── stunpunch/                    # 唯一的核心包（单二进制）
│   ├── Makefile
│   ├── files/stunpunch.config    # 统一 UCI 配置（穿透 + 边缘网关）
│   ├── files/stunpunch.init      # 唯一 procd 服务 + 配置生成 + 防火墙
│   ├── files/edge/               # 边缘网关控制脚本 / fw4 hook
│   ├── files/rpcd/               # 统一 edge rpcd 后端
│   └── src/
│       ├── stunpunch.c           # STUN / NAT 检测 / 保活 / 转发 / 状态
│       └── edge/                 # 反代 / TXT / DDNS / ACME / 端口转发模块
├── luci-app-stunpunch/           # 统一 LuCI 界面包
│   ├── htdocs/.../view/stunpunch/{status,rules,settings,proxy,portfwd,ddns,certs,system}.js
│   ├── root/usr/share/luci/menu.d, root/usr/share/rpcd/acl.d
│   └── po/zh_Hans/
├── tests/                        # 本地闭环测试（mock STUN + echo）
└── .github/workflows/build.yml   # 多架构 SDK 编译 + 发布
```

边缘网关源码位于 `stunpunch/src/edge/`，与 `stunpunch/src/stunpunch.c` 一起链接成 **同一个 `/usr/sbin/stunpunchd`**。边缘网关没有独立包、独立二进制、独立 init 或独立 UCI 文件；启动时由同一个 procd 实例拉起，并在进程内以独立线程运行。反向代理的 **TXT 模式** 将文本保存到 `/etc/stunpunch/edge/text/<规则>.txt`，长度不设固定上限。

## 安装

从 [Releases](../../releases) 下载对应架构的 apk（25.12 起为 apk 包管理）。现在只需要两个包：核心 + LuCI。

```sh
apk add --allow-untrusted ./stunpunch-*.apk ./luci-app-stunpunch-*.apk
```

升级：`apk add --allow-untrusted --force-overwrite ./stunpunch-*.apk ./luci-app-stunpunch-*.apk`。如果设备上还装着旧的 `stunpunch-proxy`，核心包会声明冲突；先 `apk del stunpunch-proxy`，安装脚本会把旧 `/etc/config/stunpunch_proxy` 中的 proxy/ddns/cert/portfwd 段迁移到统一的 `/etc/config/stunpunch`，并把证书/TXT 数据复制到 `/etc/stunpunch/edge/`。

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

`test_e2e.sh` 在回环地址上起 mock STUN 和 echo 服务，覆盖 NAT 类型判断、故障转移、UDP/TCP 转发、只保活不转发、状态与流量统计，共 15 项；`test_upnp.sh` 用 mock IGD 验证 SSDP 发现、`AddPortMapping` 和 STUN 穿透规则页的 UPnP 外部地址。

## 使用

1. LuCI → 服务 → **STUN Punch** → 设置：启用，填写 STUN 服务器（`host:port`，支持一次粘贴多个，换行/空格/逗号分隔；至少两个才能识别对称型）
2. 穿透规则：添加规则，选择 UDP/TCP、通道端口（可留空，保存时自动随机分配）、内网目标地址与端口；如果这条线路在上级光猫/路由器后面，勾选 **向上游 UPnP 申请端口映射**，并选择能到达上级的接口（例如 WAN2 对应的 `lan4`）
3. 如果想让内核直接转发，**Kernel DNAT Fast Path** 默认就是开启的；它按整个 WAN 防火墙区域匹配，不需要选择 Bind Interface，只要保持 **自动防火墙放行** 开启。它匹配的是本地通道端口，不是 STUN 外部端口；外网端口变化不需要改规则。内核转发的流量不会计入规则的字节数和连接数限制
4. STUN 穿透规则页查看探测到的 **公网地址**、NAT 类型和 **UPnP 映射状态**；UPnP 成功时表格会显示 `UPnP` 来源和外部 `IP:端口`；`Data path` 列显示 `DNAT` 或 `用户态转发`
5. 常见玩法：暴露 WireGuard 的 UDP 端口做 P2P 组网；暴露 NAS 的 Web/管理端口；二级 NAT 后没有 STUN over TCP 时，用上游 UPnP 映射 TCP 端口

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
rule nas udp 20000 192.168.1.100 5000 1 - - 0 - 0
rule nas-tcp tcp 26800 192.168.5.30 5666 1 - lan4 1 26800 0
```

`priority_file` 保存最近成功应答的 STUN 服务器顺序：下次启动/重载时这些服务器排在前面，失败过的服务器不会从配置里删除。成功完成 STUN over TCP 的服务器会在行尾多一个 `tcp` 标记，设置页据此单独列出本机验证过的 TCP STUN 服务器（不做实时探测）。TCP 保活只有在响应里拿到映射端口才算成功；拿不到端口会立即按顺序换下一台，整圈都失败后才等待 30 秒再重试。

`log_file` 保存全部日志，超过 512 KiB 轮转为 `.old`；系统日志（`logread`）只写启动/停止、错误、NAT 类型、映射变化和自动保活结果，连接明细与 STUN 服务器探测只留在 `log_file`。

`auto_keepalive 1` 时，守护进程用专用 UDP/TCP 探测 socket 分别测量映射空闲存活时间：正式规则先按手动 `interval` 保活，探测按 10→20→40→80→160→300 秒递增，找到失效点后用最后存活时间的 1/2 作为候选自动间隔。**只有候选值大于手动 `interval` 时才会上调正式间隔；候选值小于或等于手动值时，保留手动值，绝不把用户设置改小。** 自动值上限 120 秒。探测 socket 不承载正式流量，不会中断穿透；每小时重新测一次。关闭自动保活时只使用手动 `interval`。

`rule` 一行：`rule <名称> <udp|tcp> <监听端口> <目标地址> <目标端口> <是否转发> <绑定源IP|-> <绑定网卡|-> <UPnP 1|0> <外部端口|-> <fast_path 1|0>`

`fast_path` 默认 1，使用 fw4 redirect 按整个 WAN 区域匹配，不需要绑定接口；目标地址解析失败时该规则自动退回用户态转发。旧的不带 `fast_path` 字段的生成配置按 1 处理；要关闭某条规则的内核快路径，显式写 0。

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
7. 开启 fast_path 时，init 额外写一条 fw4 `redirect`，匹配本地通道端口并 DNAT 到目标；daemon 继续用原 socket 做 STUN/保活。上游 NAT 已经把外部映射端口改写成本地端口，所以规则不需要随外部端口变化。

## NAT 兼容性

| NAT 类型 | UDP 穿透 | TCP 穿透 |
|---|---|---|
| 无 NAT / 全锥形 | ✅ | ✅ |
| 受限 / 端口受限锥形 | ✅（外部需先发包或由服务端发起） | ⚠️ 实验性 |
| 对称型 | ❌ | ❌ |

## FAQ

**Q: STUN 穿透规则页显示对称型 NAT？** 换网络（公网 IP / IPv6）或向运营商申请公网地址；STUN 打洞对对称型无效。

**Q: 公网端口会变吗？** 锥形 NAT 下保活不断则端口稳定；重拨/断电后可能变化，STUN 穿透规则页实时刷新。

**Q: 防火墙规则残留？** 规则以 `stunpunch_<端口>_<协议>` 命名写入 `/etc/config/firewall`，停服或下次启动都会先清理；也可以在“设置”里关闭自动放行自己管理。

**Q: 老固件（iptables/fw3）能用吗？** 自动放行是写 UCI 规则交给 **fw4（nftables）** 执行的，25.12 默认就是 fw4；fw3/iptables 环境不会自动放行，需要自己开放通道端口。

**Q: STUN 穿透规则页中，TCP 规则为什么有时不显示公网端口？** TCP 映射只能通过一条从同一本地端口出站的保活连接，向 **支持 STUN over TCP** 的服务器查询才能学到。多数公共 STUN（miwifi、cloudflare 等）只开 UDP；列表里没有任何支持 TCP 的服务器时，外网端口就是未知的，此时不会拿本地监听端口冒充。加一台支持 TCP 3478 的 STUN 后，STUN 穿透规则页会显示真实的外部端口。NAT 类型为“无 NAT（公网直出）”时外部端口就是本地端口，可以直接显示。另一种办法是勾选“向上游 UPnP 申请端口映射”，由上级 IGD 返回确定的 `外部IP:端口`。

**Q: 上游 UPnP 映射失败怎么办？** 先确认上级光猫/路由器本身已开启 UPnP（本插件是客户端，不能替它打开开关），并且规则里选择了能到达上级的接口（如 `lan4`）。STUN 穿透规则页的 UPnP 列会显示 `probing` / `error` 和错误原因；如果上级没有 IGD 或禁用了 SSDP/1900，插件无法发现它。此时 TCP 在二级 NAT 后没有可行的打洞路径，建议让运营商改桥接或使用 WAN1 的公网入口。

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
- **Kernel DNAT fast path enabled by default**: fw4 forwards the local channel port directly to the LAN target while the daemon keeps STUN/keepalive; it matches the whole WAN zone, so no Bind Interface is required, and the built-in relay can be disabled for DNAT-only operation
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

The daemon binds the channel port, refreshes the mapping with STUN Binding requests, compares mappings from two servers to detect symmetric NAT, and uses `CHANGE-REQUEST` for the full-cone test. Inbound traffic on the channel port is relayed to the configured LAN target. Firewall rules are applied to the local channel port, because fw4 evaluates the input chain after NAT translation. With fast path enabled, fw4 also installs a redirect for that local port, so the kernel DNATs new inbound connections to the target while the daemon keeps the STUN mapping alive.
