# 设计说明与路线图

## 定位

在 ImmortalWrt/OpenWrt 25.12 上实现 Lucky 风格的 STUN 内网穿透：**NAT 映射保活 + 公网端口暴露 + 内网转发**，不做双端 P2P 打洞。目标设备是家用路由器，约束是「小体积、少依赖、无需 Go/Node 运行时」。

## 架构

```
LuCI (JS 视图)
   │  UCI /etc/config/stunpunch
   ▼
/etc/init.d/stunpunch  ── 生成 /var/run/stunpunch/stunpunch.conf
   │                   ── 维护 firewall 规则（stunpunch_<port>_<proto>）
   ▼
/usr/sbin/stunpunchd   ── 单进程单线程 poll 事件循环
   ├── STUN 客户端（UDP / TCP）
   ├── NAT 类型检测（双向映射对比 + CHANGE-REQUEST）
   ├── 通道保活（UDP socket / TCP hold 连接）
   ├── 内置转发（UDP peer socket / TCP 双向缓冲）
   └── 状态输出 /var/run/stunpunch/status.json
```

守护进程不依赖 libuci：init 脚本把 UCI 拍平成行式配置，daemon 只做简单解析，便于单测和跨发行版复用。

## 关键设计取舍

| 问题 | 做法 | 原因 |
|---|---|---|
| NAT 类型判定的假阳性 | 第二个服务器探测复用**同一个 socket** | 新 socket 会换本地端口，任何 NAT 都会被误判为对称型 |
| 全锥形 vs 受限锥形 | `CHANGE-REQUEST` 并校验响应源地址 | 只看「有没有回包」会把服务器重传误判成全锥形 |
| 外部端口 vs 防火墙端口 | 放行**本地通道端口** | fw4 的 input 链在 DNAT 之后，看到的已是本地端口 |
| 防火墙持久化 | 写 UCI `config rule`，而不是运行时 `nft insert` | `fw4 reload` 会清掉运行时规则；UCI 规则可持久、可清理 |
| 保活期间的外部数据 | STUN 收包循环里把非 STUN 包交给转发回调 | 否则保活那几毫秒内的入站数据会被丢掉 |
| UDP 并发 | 每个外部对端一个 socket（LRU 上限） | 单 socket `sendto` 到目标无法区分回包归属 |
| TCP 端口复用 | 监听 socket 与 hold 连接都开 `SO_REUSEPORT` | 同一端口既要接客又要出站建连 |
| STUN 服务器故障 | 列表轮询 + 记住上次可用项 | 单个公共服务器挂掉不应让整机失联 |

## 已知限制

- 对称型 NAT 无法穿透（原理限制）
- TCP 通道为实验性，依赖具体固件的 NAT 行为
- 仅 IPv4；IPv6 有公网地址时不需要 STUN，暂未纳入
- 单进程单线程：规则数、并发 peer 数有上限（默认 64 条规则 / 每条 16 peer、16 连接）
- 无 UPnP/NAT-PMP 回退（后续可加）

## 路线图

1. **v1.1（当前）**：统一两个分支的内核与界面，修 NAT 检测/防火墙/TCP 帧格式问题，CI 恢复多架构 apk 构建
2. v1.2：状态页增加历史曲线（公网端口变化）、按规则限速
3. v1.3：IPv6 直出模式（无 NAT 时跳过 STUN）
4. 后续：UPnP/NAT-PMP 回退、多 WAN 自动选路

## 历史说明

仓库曾有两个独立起点的分支：`main`（模块化 C，三页 LuCI，fw4 直接调 nft）与 `stunnat-plugin`（单文件内核，状态/日志/测试更完整）。两者无共同祖先，直接 `git merge` 只会得到无关历史冲突。v1.1 采用「stunnat 内核 + main 的包结构与三页 UI」重写，统一命名为 stunpunch，并保留 `stunnat-plugin` 分支作为参考。
