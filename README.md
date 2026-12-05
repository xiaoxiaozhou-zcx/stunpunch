# stunpunch — ImmortalWrt/OpenWrt STUN 内网穿透插件

[English](#english) · 简体中文

在路由器上复刻 [Lucky](https://github.com/gdy666/lucky) 的 **STUN 内网穿透** 功能：通过 STUN 保活 NAT 映射，把「公网 IP:端口」稳定地暴露出来，并可将流量转发到内网服务（NAS、监控、Web 等）。纯 C 实现，单二进制守护进程 + LuCI 界面，体积极小。

> ⚠️ **原理与限制**：STUN 穿透只对 **锥形 NAT（Cone NAT）** 有效，对称型 NAT（Symmetric）下通常无效。插件会自动检测 NAT 类型并在状态页明确提示。无公网 IP 的大内网（运营商级 NAT）环境下，UDP 打洞成功率较高；TCP 打洞为实验性功能。

## 功能

- 🔍 STUN Binding 获取公网映射 `IP:Port`，自动检测 NAT 类型（Full Cone / Cone / Symmetric）
- 🕳️ UDP 穿透通道（保活 + 内置端口转发到内网任意主机）
- 🕳️ TCP 穿透通道（实验性，`SO_REUSEPORT` 打洞 + 转发）
- 🧱 fw4/nftables 防火墙自动放行探测到的公网端口
- 📊 LuCI 界面：状态页（实时公网地址/在线状态/流量）、穿透规则管理、全局设置
- 🌐 中文 / 英文 i18n
- 🔁 通道有效性检测、掉线自动重新打通、procd 开机自启
- 🧩 多拨支持：可指定绑定源 IP / 网卡

## 目录结构

```
stunpunch/
├── stunpunch/                 # 守护进程包（C，无第三方依赖）
│   ├── Makefile               # OpenWrt 包定义
│   ├── files/stunpunch.config # UCI 默认配置
│   └── src/
│       ├── stun.c/h           # STUN 客户端 + NAT 类型检测（RFC 5389/3489）
│       ├── config.c/h         # UCI 配置解析
│       └── main.c             # 保活打洞 / 端口转发 / 防火墙 / 状态输出
└── luci-app-stunpunch/        # LuCI 界面包
    ├── htdocs/.../view/stunpunch/  # 状态 / 规则 / 设置 三个页面
    ├── root/etc/init.d/stunpunch   # procd 服务
    └── po/zh_Hans/            # 简体中文翻译
```

## 安装

### 直接安装 apk（aarch64）

从 [Releases](../../releases) 下载对应架构的 apk 包：

```sh
apk update
apk add --allow-untrusted ./stunpunch-*.apk ./luci-app-stunpunch-*.apk
```

### 从源码编译（ImmortalWrt 25.12 / apk）

```sh
# 0. 宿主依赖（SDK 预检必需）：gawk rsync file libncurses-dev build-essential zstd
# 1. 下载 25.12-SNAPSHOT SDK（aarch64 = armsr/armv8）
wget https://downloads.immortalwrt.org/releases/25.12-SNAPSHOT/targets/armsr/armv8/immortalwrt-sdk-*.tar.zst
tar --zstd -xf immortalwrt-sdk-*.tar.zst && cd immortalwrt-sdk-*

# 2a. 只编译守护进程（无需 feeds）
cp -r /path/to/stunpunch/stunpunch package/stunpunch
make defconfig && make package/stunpunch/compile V=s

# 2b. 编译 LuCI 界面（需要 luci feed）
echo "src-link stunpunch /path/to/stunpunch" >> feeds.conf.default
./scripts/feeds update -a && ./scripts/feeds install -a
./scripts/feeds install stunpunch luci-app-stunpunch
make defconfig && make package/luci-app-stunpunch/compile V=s
```

产物在 `bin/packages/<arch>/stunpunch/`（`.apk`，25.12 起使用 apk 包管理）。

## 使用

1. LuCI → 服务 → **STUN Punch** → 设置：启用，配置 STUN 服务器（内置小米/Cloudflare/Syncthing 公共服务器）
2. 穿透规则：添加规则 —— 选择穿透类型（IPv4-UDP / IPv4-TCP）、穿透通道监听端口（建议 >10240）、内网目标 IP:端口
3. 状态页查看探测到的 **公网地址** 和 NAT 类型；把 `公网IP:端口` 提供给外网访问者
4. 常见玩法：配合 WireGuard —— 用 STUN 穿透暴露的 UDP 端口承载 WireGuard，全速 P2P 组网

## NAT 兼容性

| NAT 类型 | UDP 穿透 | TCP 穿透 |
|---|---|---|
| Full Cone | ✅ | ✅ |
| Restricted Cone | ✅ | ✅（实验性） |
| Port-Restricted Cone | ✅ | ⚠️ 需双方配合 |
| Symmetric | ❌ | ❌ |

## FAQ

**Q: 状态页显示对称型 NAT 怎么办？**
A: STUN 打洞对此类网络无效。可以尝试向运营商申请公网 IP、改用 IPv6（光猫关闭 IPv6 防火墙），或使用中转型穿透服务。

**Q: 公网端口会变吗？**
A: 锥形 NAT 下只要保活不间断，映射端口保持稳定。断电/断线重拨后端口可能变化，状态页会实时显示。

**Q: 防火墙规则残留？**
A: 守护进程退出时自动清理 `stunpunch:` 标记的 nft 规则；`service stunpunch restart` 也会先清后建。

## 开源协议

GPL-3.0-or-later。STUN 穿透思路参考 [Lucky](https://github.com/gdy666/lucky)（本项目为独立 C 实现，未复用其代码）。

---

# English

**stunpunch** ports Lucky's *STUN NAT traversal* to ImmortalWrt/OpenWrt: it keeps a NAT mapping alive via STUN, learns the external `IP:Port`, and relays traffic to a LAN service. A tiny C daemon plus a LuCI UI.

> Works behind **cone NAT** only; symmetric NAT is detected and reported. TCP punching is experimental.

## Features

- STUN Binding-based external address discovery + NAT classification
- UDP punch channel (keepalive + built-in port forwarding)
- TCP punch channel (experimental)
- Automatic fw4/nftables firewall hole for the discovered port
- LuCI UI: status / rules / settings, English + Chinese
- Channel liveness check & auto re-punch, procd startup

See the Chinese section above for install/build/usage instructions.
