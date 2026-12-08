# 设计说明与路线图

## 定位

在 ImmortalWrt/OpenWrt 25.12 上实现路由器端的 STUN 内网穿透：**NAT 映射保活 + 公网端口暴露 + 内网转发**，不做双端 P2P 打洞。目标设备是家用路由器，约束是「小体积、少依赖、无需 Go/Node 运行时」。

## 架构

```
LuCI (JS 视图)
   │  UCI /etc/config/stunpunch
   ▼
/etc/init.d/stunpunch  ── 生成 /var/run/stunpunch/stunpunch.conf
   │                   ── 维护 firewall 规则（ACCEPT；fast_path 时另加 DNAT）
   ▼
/usr/sbin/stunpunchd   ── 单进程：核心 poll 事件循环 + 内置边缘线程
   ├── STUN 客户端（UDP / TCP）
   ├── NAT 类型检测（双向映射对比 + CHANGE-REQUEST）
   ├── 通道保活（UDP socket / TCP hold 连接）
   ├── 内置转发（UDP peer socket / TCP 双向缓冲，用户态回退数据面）
   ├── 内置边缘线程（反向代理 / TXT / DDNS / ACME / 端口转发）
   └── 状态输出 /var/run/stunpunch/status.json
```

边缘网关与 STUN 核心共用同一个 `stunpunchd` 进程和同一份 `/etc/config/stunpunch`，不再有独立的 `stunpunch-proxy` 二进制或服务。

默认数据面是 `fast_path`：把「本地端口 -> 内网目标」交给 fw4/nft DNAT，daemon 只保留 STUN、NAT 检测、保活和状态输出；DNAT 规则未命中时回退到内置 relay。

守护进程不依赖 libuci：init 脚本把 UCI 拍平成行式配置，daemon 只做简单解析，便于单测和跨发行版复用。

## 数据面方案：relay 与 fast_path

默认数据面是 `fast_path`：外部连接先到本地 `listen_port`，由 fw4/nft 直接 DNAT 到目标；DNAT 规则不存在时由 daemon relay 回退。`fast_path` 不改变 STUN、NAT 检测、保活和 UPnP。

### 端口关系

以当前上级 NAT 拓扑为例：

```text
外网客户端 -> 公网 IP:123
             ↓ 上游 NAT 改写
        路由器本地 10.98.3.198:456
             ↓ fw4/nft DNAT
        内网目标 192.168.5.30:5666
```

- `123` 是 STUN 发现的外部映射端口，只给外网客户端看。
- `456` 是规则里的 `listen_port`，也是路由器防火墙实际看到的入站目的端口。UI 允许留空，保存时在 20000–60000 范围内随机分配一个未被本插件其他规则占用的端口。
- `5666` 是目标端口。
- DNAT 必须匹配 `456`，不能匹配 `123`。外部端口变化时，DNAT 不需要更新。
- 如果路由器自己就是公网入口，`123` 和 `456` 相同，规则仍然匹配 `listen_port`。

### DNAT 规则

首版对 `target_host` 可解析且 `fast_path=1` 的规则生成 fw4 DNAT redirect；不要求 `forward=1`，因此可以关闭内置转发只走内核 DNAT。`fast_path` 默认 1：

```text
src=wan, proto=<tcp|udp>, src_dport=<listen_port>, dest=lan,
dest_ip=<target_ip>, dest_port=<target_port>
```

- fw4 redirect 只能按 WAN 区域匹配，不能按单个接口匹配；当前 DNAT 作用于整个 `wan` 区域，因此不要求规则绑定接口。多 WAN 精确接口过滤留到下一阶段。
- redirect 匹配本地 `listen_port`。STUN 保活回包是已有出站连接，NAT 只对新连接生效，通常不会被 redirect 走；如果实测发现 TCP hold 被劫持，再改用带 `iifname` + `ct state new` 的独立 nft 链。
- 目标地址优先使用 IPv4 字面地址；hostname 由 init 用 `resolveip` 解析，解析失败则该规则退回 relay。

### 保活

- UDP：仍由 daemon 用绑定 `listen_port` 的 socket 向 STUN 服务器发 Binding；DNAT 只影响入站新连接，不影响出站保活。
- TCP：仍由 daemon 的 hold socket 从 `listen_port` 连 STUN 服务器；监听 socket 和 hold socket 继续共用端口。
- 自动保活：正式规则启动时先按手动 `interval` 保活；专用探测 socket 按 10→20→40→80→160→300 秒递增测量，测出失效点后取最后存活时间的 1/2 作为正式间隔（10–120 秒），每小时复测。探测失败时 UDP 会先重试两次，避免单包丢失误判。
- 因此 `fast_path` 下 daemon 不再搬运数据，但 STUN 探测、NAT 检测、保活、外部端口展示仍由 daemon 负责。

### 落地顺序与验收

1. 先在单条 TCP 规则上临时加 DNAT，保留 relay；外网客户端验证目标可达。
2. 观察 `stunpunchd` CPU/IO 不再随流量增长，`tcp_conns` 不增加；保活 hold 不掉、映射端口不漂移。
3. `conntrack` 能看到 DNAT 五元组；有条件时确认是否出现 `[HW_OFFLOAD]`。
4. 关闭 fast_path 后防火墙 DNAT 清理干净，relay 自动恢复。
5. UCI/UI 开关默认开启；首版按整个 WAN 防火墙区域匹配，只支持 IPv4 目标。

当前代码已接入 `fast_path` 配置项、UCI redirect 和状态字段；默认开启，按整个 WAN 区域匹配，不需要绑定接口。已打包为 `1.2.0-r15` 并安装到测试路由器，验证了 UCI redirect 生成、`fw4` DNAT 计数、`status` 字段和外部 TCP 连接；`forward=0` 时 TCP 11058/11059 仍返回 200/302，证明可关闭内置转发只走内核 DNAT。UDP 数据面用临时规则 `26998 -> 192.168.5.30:53` 做了端到端 DNS 查询：公网映射端口返回 61 字节响应，nft DNAT 计数为 1 包/57 字节，daemon 的 `peers/conns/bytes` 保持 0，确认走内核快路径。实际业务端口的长期稳定性仍需观察。

## 关键设计取舍

| 问题 | 做法 | 原因 |
|---|---|---|
| NAT 类型判定的假阳性 | 第二个服务器探测复用**同一个 socket** | 新 socket 会换本地端口，任何 NAT 都会被误判为对称型 |
| 全锥形 vs 受限锥形 | `CHANGE-REQUEST` 并校验响应源地址 | 只看「有没有回包」会把服务器重传误判成全锥形 |
| 外部端口 vs 防火墙端口 | 放行**本地通道端口** | fw4 的 input 链在 DNAT 之后，看到的已是本地端口 |
| fast_path 的 DNAT 端口 | 只匹配本地 `listen_port`，不匹配 STUN 外部映射端口 | 上游 NAT 已把外部端口改写成本地端口；外部端口变化不需要更新 DNAT |
| fast_path 与保活 | fw4 redirect 匹配 WAN 区域 + 本地 `listen_port` | NAT 只对新连接生效，STUN 回包属于 established；实测 TCP hold 异常时再改用 `iifname` + `ct state new` 的 nft 链 |
| fast_path 防火墙持久化 | 当前用 UCI redirect；需要精确 `iifname`/`ct state` 时改用独立 nft 链，并在 init 启动和 firewall reload 后重放 | UCI redirect 易持久；nft 能表达 `iifname`/`ct state` |
| ACCEPT 规则持久化 | 写 UCI `config rule`，而不是运行时 `nft insert` | `fw4 reload` 会清掉运行时规则；UCI 规则可持久、可清理 |
| 保活期间的外部数据 | STUN 收包循环里把非 STUN 包交给转发回调 | 否则保活那几毫秒内的入站数据会被丢掉 |
| UDP 并发 | 每个外部对端一个 socket（LRU 上限） | 单 socket `sendto` 到目标无法区分回包归属 |
| TCP 端口复用 | 监听 socket 与 hold 连接都开 `SO_REUSEPORT` | 同一端口既要接客又要出站建连 |
| STUN 服务器故障 | 列表轮询 + 记住上次可用项 | 单个公共服务器挂掉不应让整机失联 |

## 已知限制

- 对称型 NAT 无法穿透（原理限制）
- TCP 通道为实验性，依赖具体固件的 NAT 行为
- 仅 IPv4；IPv6 有公网地址时不需要 STUN，暂未纳入
- 单进程单线程 relay：规则数、并发 peer 数有上限（默认 64 条规则 / 每条 16 peer、16 连接）
- fast_path 绕过 daemon 的 `max_conns`、`max_peers`、per-peer 统计和逐连接日志；需要 nft conntrack 限制，或接受统计降级
- fast_path 首版按整个 WAN 区域匹配，不绑定单个 WAN 接口；目标优先 IPv4 字面地址，hostname 解析失败则回退 relay；多 WAN 精确接口过滤后续再做
- 已支持 UPnP IGD；NAT-PMP 尚未实现
- NPU 对 v4 DNAT 的硬件卸载未实测；内核 DNAT 不承诺线速

## 路线图

1. **当前 1.2.x**：relay、UPnP、自动保活、TCP/UDP 转发稳定运行；CI 多架构 apk 构建待恢复
2. **当前（fast_path）**：单规则 DNAT 默认开启，按整个 WAN 区域匹配；验证外部访问、保活不断、CPU/IO 下降；上机检查 conntrack 和 NPU offload
3. **fast_path 完善**：按单个 WAN 接口精确下发、连接数限制、状态/统计标注、回退开关；再评估多 WAN 自动选路
4. **后续**：IPv6 直出、NAT-PMP、状态页历史曲线/限速

## 历史说明

仓库曾有两个独立起点的分支：`main`（模块化 C，三页 LuCI，fw4 直接调 nft）与 `stunnat-plugin`（单文件内核，状态/日志/测试更完整）。两者无共同祖先，直接 `git merge` 只会得到无关历史冲突。v1.1 采用「stunnat 内核 + main 的包结构与三页 UI」重写，统一命名为 stunpunch，并保留 `stunnat-plugin` 分支作为参考。
