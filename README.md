# stunnat — ImmortalWrt / OpenWrt STUN 穿透插件

轻量级 **STUN 内网穿透** 插件，功能对齐 [Lucky](https://github.com/gdy666/lucky) 的
「STUN 内网穿透」模块：通过 STUN 协议发现 NAT 映射的公网地址并周期保活，
把映射端口上的流量转发到内网服务。提供 LuCI 图形界面，适配 **ImmortalWrt 25.12**
（OpenWrt 23.05+ 亦可编译使用）。

> **A lightweight STUN NAT traversal addon for ImmortalWrt/OpenWrt** —
> NAT type detection, mapping keep-alive and a built-in UDP/TCP relay,
> with a LuCI web UI. Inspired by the STUN traversal module of Lucky.

## 功能特性

| 功能 | 说明 |
| --- | --- |
| 穿透规则管理 | 多条规则，每条规则 = 穿透通道监听端口 + 目标地址/端口（内置转发） |
| NAT 类型检测 | 自动区分：无 NAT / 全锥形 (NAT1) / 受限锥形 / 对称型 (NAT4) / UDP 被阻断 |
| 映射保活 | 按可配置间隔在穿透通道上发送 STUN Binding 请求，防止 NAT 回收映射 |
| 公网映射地址 | 自动发现并展示 `公网IP:映射端口`，映射变化时记录日志 |
| 内置转发 | UDP 每对端独立回程套接字（支持多对端）；TCP 连接级双向转发 |
| 防火墙自动放行 | 可选，自动维护独立 `nftables` 表放行监听端口（不影响主防火墙规则） |
| 状态与日志 | JSON 状态文件 + 轮转日志；LuCI 实时刷新、一键检测 NAT、查看日志 |
| 命令行工具 | `stunnat --nat-test [--json]` 可独立用于网络诊断 |

## 工作原理

```
 外部客户端                    NAT (全锥形)                 路由器/内网主机
    |                             |                          stunnat
    |  UDP -> 公网IP:映射端口      |                          |- 穿透通道 :20000
    |--------------------------->|  转发到 内网IP:20000       |- 保活: STUN binding
    |                             |------------------------->|  (每 25s 一次)
    |                             |                          |
    |                             |   内置转发 -> 目标服务     |
    |                             |            192.168.1.10:80
```

1. `stunnat` 在穿透通道监听端口上持有 UDP 套接字（TCP 规则则保持一条出站连接）。
2. 周期性地通过该套接字向 STUN 服务器发送 Binding 请求，获得 NAT 分配的
   `公网IP:映射端口` 并保持映射存活。
3. 外部流量发往该公网映射地址时，由内置转发送到目标服务；回程流量按对端
   独立路由，多个客户端互不干扰。

**前提条件**：NAT 类型须为全锥形（NAT1）或至少受限锥形；**对称型（NAT4）无效**。
若光猫拨号，请在光猫后台设置 DMZ 指向主路由；建议将本插件运行在主路由上。

## 安装

### 方式一：从 Releases 下载

从 [Releases](../../releases) 页面下载对应架构的 `.ipk`，然后：

```sh
scp stunnat_*.ipk luci-app-stunnat_*.ipk root@192.168.1.1:/tmp/
ssh root@192.168.1.1 "opkg install /tmp/stunnat_*.ipk /tmp/luci-app-stunnat_*.ipk"
```

### 方式二：SDK / buildroot 编译

```sh
# 1. 准备 ImmortalWrt SDK（以 25.12.2 x86-64 为例）
tar --zstd -xf immortalwrt-sdk-25.12.2-*.tar.zst
cd immortalwrt-sdk-*

# 2. 添加本仓库为 feed
echo "src-link stunnat /path/to/stunnat" >> feeds.conf.default
./scripts/feeds update stunnat
./scripts/feeds install -a -p stunnat

# 3. 勾选并编译
make defconfig
make package/stunnat/compile V=s
make package/luci-app-stunnat/compile V=s
# 产物在 bin/packages/<arch>/stunnat/
```

> `luci-app-stunnat` 依赖 `feeds/luci/luci.mk`，请先执行
> `./scripts/feeds update luci && ./scripts/feeds install -a -p luci`。

### 方式三：手动编译（仅守护进程）

```sh
gcc -O2 -Wall -std=gnu11 -o stunnat stunnat/src/stunnat.c
./stunnat -c my.conf --nat-test      # 诊断 NAT 类型
```

## 使用说明

1. LuCI → **服务 → STUN 穿透**。
2. 「基本设置」填写 STUN 服务器（默认 `stun.qq.com:3478`，可换
   `stun.miwifi.com`、`stun.l.google.com:19302` 等），**备用 STUN 服务器**
   用于区分对称型 NAT，建议填写一个与主服务器不同 IP 的地址。
3. 「穿透规则」添加规则：
   - **名称**：随意，如 `nas-web`；
   - **协议**：UDP / TCP（TCP 为实验性）；
   - **穿透通道监听端口**：本机空闲端口，建议 > 10240，多条规则不能重复；
   - **目标地址 / 目标端口**：内网服务（如 `192.168.1.100:80`）。
4. 勾选「启用服务」→ **保存并应用**。
5. 在「运行状态」查看 NAT 类型与 `公网IP:映射端口`，外部客户端访问该地址即可
   到达内网服务。映射地址**不固定**，会在 NAT 重新分配后变化。

命令行诊断：

```sh
stunnat --nat-test            # 输出 NAT 类型 / 公网地址
stunnat --nat-test --json     # JSON 格式，便于脚本使用
logread -e stunnat            # 查看系统日志
cat /var/stunnat/status.json  # 运行状态
```

## 与 Lucky STUN 穿透的对照

| Lucky 功能 | 本插件 | 说明 |
| --- | --- | --- |
| 穿透规则（名称/协议/监听端口/目标） | ✅ | LuCI 中增删改 |
| NAT 类型 / 公网地址检测 | ✅ | 含全锥形、受限锥形、对称型细分 |
| 通道有效性检测（保活） | ✅ | 可配置间隔，默认 25s |
| 内置端口转发 | ✅ | UDP 多对端 + TCP 连接级转发 |
| 防火墙自动放行 | ✅ | 独立 nftables 表，可关闭 |
| 规则日志 | ✅ | `/var/stunnat/stunnat.log` + LuCI 查看 |
| NAT-PMP / UPnP 打洞 | ❌ | 计划中 |
| IPv6 | ❌ | 当前仅 IPv4 |
| 定制模式高级参数 | ❌ | 仅保留常用参数 |

## 测试

无需联网和真实 NAT，回环即可完整验证（模拟 STUN 服务器 + 回显服务）：

```sh
bash tests/test_e2e.sh
```

覆盖：4 种 NAT 类型判定、UDP 多对端中继、TCP 保活连接与中继、状态文件输出。
当前 **10/10 通过**。

## 已知限制

- **对称型 NAT（NAT4）下无法穿透**，这是 STUN 技术本身的限制；
- 公网映射端口由 NAT 分配，**不固定**、无规律变化，建议配合 DDNS + 客户端
  动态获取，或使用支持回调的服务；
- TCP 穿透依赖「出站连接保持 + 同端口复用（SO_REUSEPORT）」的技巧，
  仅在部分全锥形 NAT 下有效，标记为实验性；
- 仅支持 IPv4；
- 内置转发无法获取访问者真实 IP（与 Lucky 相同），如需真实 IP 请在上游路由
  直接做端口转发而不使用内置转发。

## 目录结构

```
stunnat/                 守护进程包（C 实现，无外部依赖）
  src/stunnat.c          STUN 客户端 / NAT 检测 / 保活 / 中继
  files/stunnat.init     procd 启动脚本（生成配置、nftables 放行）
  files/stunnat.config   UCI 默认配置
luci-app-stunnat/        LuCI 界面（JS view）
tests/                   mock STUN 服务器 + 端到端测试
.github/workflows/       CI：主机测试 + SDK 编译 + Release 发布
```

## 许可证

[GPL-2.0-only](LICENSE)

## 致谢

- [Lucky](https://github.com/gdy666/lucky) — 功能设计参考
- [Natter](https://github.com/MikeWang000000/Natter)、
  [NATMap](https://github.com/heiher/natmap) — STUN 穿透思路参考
- [RFC 5389](https://www.rfc-editor.org/rfc/rfc5389) / [RFC 3489](https://www.rfc-editor.org/rfc/rfc3489) — STUN 协议
