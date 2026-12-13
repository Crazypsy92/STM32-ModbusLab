# STM32-ModbusLab V1.0 实验总台账与排坑汇总

> 归档日期：2026-12-13（Asia/Shanghai）｜版本：V1.0 正式封盘
> 数据口径：本文所有 Flash/RAM、帧数、RTT、超时/回滚毫秒数、吞吐保持率，均取自 `docs/hw_verify/` 下已归档的 CSV / 日志 / README，不引用记忆值。
> 状态口径：严格区分 `HOST PASS`（纯 C 主机单测）、`BUILD PASS`（固件构建）、`BUS PASS`（双板物理总线实测）、`TARGET LOOPBACK PASS`（单板软件回环）、`NOT TESTED`。
> 证据根目录：[docs/hw_verify](hw_verify/)（`stage3` / `stage4` / `stage5` / `stage6` / `ttl_fc03` / `v1_0_rc`）。
> 封版数据以 V1.0-RC 复跑为准：`v1_0_rc/README.md` 记录 2026-12-13 20:19–20:30 的 PENDING 置位补强后复跑，本文凡标「V1.0-RC」的数字均出自该轮。

---

## 0. 封版结论与冻结快照

### 0.1 状态矩阵

| 验收项 | 状态 | 一句话证据 |
|---|---|---|
| Host 协议 / 路由 / 调度 / 改参单测 | **HOST PASS** | GCC `-Werror` + ASan/UBSan，0 error / 0 warning；`regmap_gen.py --check` 通过；`AUDIT PASS` |
| Debug / Release 固件 | **BUILD PASS** | 0 error，自有代码 0 warning；Debug 34,860 B / 5,544 B，Release 20,460 B / 5,536 B |
| 双板 115200 8E1 主从闭环 | **BUS PASS** | Stage 4 起 21 步 `pass=21 fail=0 skip=0`；Stage 3 首通为 20/0/1 且两轮逐字节一致 |
| 双板 9600 8E1 | **BUS PASS** | 21/21；2,000 次压测 `torn=0`（115200 档为 10,000 次） |
| 双板 19200 8E1（规范分界） | **BUS PASS** | T1.5=860 µs / T3.5=2006 µs，1200 帧读写 0 失败 |
| 4 逻辑从站 + 抗雪崩调度 | **BUS PASS** | 退避后 0x01 保持率 98.0% / 99.0%（两轮），恢复 3104 / 3056 ms |
| FC08 诊断 + RTT 直方图 | **BUS PASS** | 注入增量 11/5/2/6/3/3 全对；180 s 25,715 帧，0 超时/CRC/串口错 |
| 安全改参 + Flash + IWDG | **BUS PASS** | 7146 ms 回滚；1994 ms 自救；站号 1→2 回滚 6805 ms、复位后保持 |
| 点表单一数据源 | **PASS** | `tools/regmap.json` → `regmap_gen.py --check`，`modbus.h`/生成头/JSON 三方一致 |
| 长线 / 终端偏置 / 示波器级时序 / 其它非默认波特率 | **NOT TESTED** | 见 §5 口径说明 |

### 0.2 冻结参数

| 项目 | 值 |
|---|---|
| MCU / 时钟 | STM32F103C8T6，HSE 8 MHz × PLL9 = 72 MHz |
| 通信口 | USART2，`PA2=TX` / `PA3=RX`，自动流向 TTL↔RS485 模块（无 DE//RE） |
| 默认帧格式 | 115200 8E1，CRC-16/MODBUS 低字节先发，ADU 4..256 B，站号 1 |
| 波特率 | 运行期白名单 1200..115200；已实测 9600 / 19200 / 115200 三档 8E1 |
| 功能码 | FC01/02/03/04/05/06/08/0F/10（FC08：`0x0000` + `0x000A~0x000F`，另含厂商 `0x00F0` 快照） |
| 保持寄存器 | `0x0000–0x001F`：参数区、32 位计数器、空洞、状态区、命令区、安全改参区 |
| Debug 资源 | Flash 34,860 B / 64 KiB = **53.19%**；RAM 5,544 B / 20 KiB = **27.07%** |
| Release 资源 | Flash 20,460 B / 64 KiB = **31.22%**；RAM 5,536 B / 20 KiB = **27.03%** |
| `g_mb_stats` | **264 B**（`0x108`），Debug `0x20000728` / Release `0x20000720` |
| 改参试用窗 | 7000 ms（可配 5000–10000 ms）；Flash 末页 `0x0800FC00`，magic `MBC6` |
| IWDG | 标称 1400 ms（LSI 40 kHz，PR=64，RLR=874） |

---

## 1. 逐阶段任务明细

### 1.1 底座与通道对齐（USART1 → USART2 PA2/PA3）

**① 本阶段目标与工业痛点**

先把“字节能可靠进出”这件事做实，再谈协议。早期走 USART1 `PA9/PA10` + `PA8` 手动 DE//RE，痛点有三：半双工方向切换必须靠软件精确卡在 TC（发送完成）之后，早一点截断停止位、晚一点吃掉从站首字节；`PA8` 占一个 GPIO 且模块 `/RE` 与 `DE` 是否并接无法从固件侧证明；主机侧又没有 USB-TTL/RS485 适配器，无法用 PC 抓包交叉验证。工业现场真正需要的是“自动流向模块 + 一条确定的 USART”，把方向控制从软件职责里彻底拿掉。

**② 具体改动**

- 通信通道从 USART1 `PA9/PA10` + `PA8` 手动 DE，整体切到 USART2 `PA2=TX` / `PA3=RX`，外接宽压自动流向 TTL↔RS485 模块；删除 `PA8` 方向脚与 `BSP_MODBUS_RS485` 构建选项。
- `PA3` 配置为输入 + 内部上拉，模块未上电/断线时保持确定空闲高电平；`PA2` 复用推挽 50 MHz。
- `modbus_port.c` 端口层接口收敛：`MbPort_SendAsync()` 异步发送 + TC 后重开接收、运行期 `MbPort_SetBaud()`、按波特率计算 t1.5/t3.5、UART 错误与 t1.5 违例计数。
- 统计结构纪律：`MbStats` 前三个 32 位槽位 `requests/responses/errors` 永久冻结在偏移 0/4/8，新字段只允许**尾部追加**，Host 侧用 `_Static_assert(offsetof(...))` 逐字段钉死。
- 中断向量由 `USART1_IRQHandler` 改为 `USART2_IRQHandler`；TIM3 时基与关帧逻辑不变。

**③ 踩过的坑与修法**

| 坑 | 现象 | 定位与修法 |
|---|---|---|
| USART1 手动 DE 链路不通 | 主站 `master_requests=20 / master_timeouts=19`，从站 `frames_rx=0`，21 步只过 3 步 | 不是 CRC/波特率/站号问题：对 `PA10` 做内部上/下拉探测，从站侧下拉读到 0、上拉读到 1 → **悬空无外部驱动**；再用“绕过固件”的原始 `0x55` 注入，从站 `SR=0x00C0`、`DR=0x0000`、无 RXNE → **零字节到达**。判 `BUS BLOCKED`，不猜接线极性 |
| 主机侧无法抓包 | `lsusb` 只有两个 ST-Link，无 `/dev/ttyUSB*` | 不伪造 `BUS PASS`，改为双板 SWD 采样；TTL FC03 记为 `BLOCKED` 并保留复现步骤 |
| 端口签名不统一 | 发送/改波特率接口参数宽度不一致，易产生隐式转换 | 统一为 `MbPort_SendAsync()` / `MbPort_SetBaud()`；自本阶段起 `modbus_port.c` 在归档全量构建中 0 warning（唯一告警是 `oled_data.c` 的 2 条历史 `-Wmissing-braces`） |
| 统计结构被旧工具按偏移读取 | 追加字段会撞坏旧采样脚本 | 只追加、不复排；Host 断言 `sizeof(MbStats)==88`，并核对 ARM 侧 `g_mb_stats` 地址/大小 |

**④ 量化结果与证据**

- 单板软件回环（PA2/PA3 构建）：`step=21 pass=21 fail=0 skip=0`，含异常 04。
- 双板 PA2/PA3 物理总线：`pass=20 fail=0 skip=1`（异常 04 无远端注入钩子），从站 `frames_rx=20 requests=18 responses=17 errors=5`，两轮逐字节一致。
- 资源：Debug 27,932 B / 4,832 B（42.62% / 23.59%），Release 17,092 B / 4,824 B（26.08% / 23.55%）；`g_mb_stats` 88 B。
- 证据：[stage3/README.md](hw_verify/stage3/README.md) §2、§6、§7；[bus_attempt_summary.csv](hw_verify/stage3/raw/bus_attempt_summary.csv)、[bus_link_diag_round2.csv](hw_verify/stage3/raw/bus_link_diag_round2.csv)、[pa2a3_register_snapshot.csv](hw_verify/stage3/raw/pa2a3_register_snapshot.csv)、[bus_pa2a3_summary.csv](hw_verify/stage3/raw/bus_pa2a3_summary.csv)；[ttl_fc03/README.md](hw_verify/ttl_fc03/README.md)（TTL 阶段 `BLOCKED` 原始记录）。

---

### 1.2 Stage 3：核心 RTU 协议栈与双板主从首通

**① 本阶段目标与工业痛点**

把“串口字节流”升级为“可互操作的 Modbus RTU 从站/主站”。工业痛点是：不同厂商设备对帧长、异常码、广播语义理解不一致；主站若用阻塞等待，一个超时就把整条轮询链拖死。本阶段目标是一次性把协议语义、异常语义、广播语义和非阻塞主站状态机做成 MCU 无关的纯 C 核。

**② 具体改动**

- CRC-16/MODBUS 纯 C 实现，**低字节先发**；ADU 长度 4..256 B 严格校验。
- 从站 8 个核心功能码：FC01/02/03/04/05/06/0F/10。
- 异常码 `01`（非法功能）/`02`（非法地址）/`03`（非法数据值）/`04`（从站设备故障）。
- 站号 `0x00` 广播：执行写、**严格零回复**；异站号与坏 CRC 静默丢弃。
- 多写（FC0F/FC10）先做全量预校验，避免“写了一半才报错”。
- 非阻塞主站状态机：发送 → 等待 → 校验/超时，区分正常、异常、超时、CRC、站号/FC/长度错误。
- 协议核、主站引擎、Host 测试向量共用同一份源码，不建“测试专用实现”。

**③ 踩过的坑与修法**

| 坑 | 现象 | 定位与修法 |
|---|---|---|
| 异常 04 在总线上没有触发源 | 21 步里第 21 步只能 `skip=1` | 当时不在总线侧造假：Stage 3 只记 `pass=20 / skip=1`，异常 04 由同一协议核的单板回环 21/21 覆盖；Stage 4 再用 `HR15=0x00F4` 命令做真实总线注入补齐 |
| 广播写被当成普通请求等待回复 | 主站广播后误等响应、超时 | 主站对 `unit=0` 走“发送后静默完成”分支，`master_broadcasts` 单独计数 |
| 统计字段一改就破坏既有采样 | 旧按偏移读取的工具读到错位值 | 冻结前三字段 + 尾部追加 + `offsetof` 静态断言（Host 与 ARM 双侧核对） |
| 多写部分落盘 | 第 N 个寄存器非法时前面已写入 | FC0F/FC10 先全量校验再提交，任一项非法整帧拒绝 |

**④ 量化结果与证据**

- 双板 115200 实测：主站 `step=21 pass=20 fail=0 skip=1`，`master_requests=20 / ok=13 / broadcasts=1 / exceptions=4 / timeouts=2`，账目 `13+4+1+2=20` 闭合。
- 从站：`frames_rx=20`、`requests=18`、`responses=17`、`errors=5`，`crc_errors=1`（注入）、`ignored=1`（异站号）、`broadcast_writes=1`、`exception_replies=4`。
- Host：全部向量通过，含 `g_mb_stats` 新旧偏移断言。
- 证据：[stage3/README.md](hw_verify/stage3/README.md) §3、§4、§7；[host_test_pa2a3.log](hw_verify/stage3/raw/host_test_pa2a3.log)、[bus_pa2a3_summary.csv](hw_verify/stage3/raw/bus_pa2a3_summary.csv)、[bus_pa2a3_slave_stats.csv](hw_verify/stage3/raw/bus_pa2a3_slave_stats.csv)、[swd_pa2a3_master_final.log](hw_verify/stage3/raw/swd_pa2a3_master_final.log)。

---

### 1.3 Stage 4：工业寄存器模型、原子快照与字节序

**① 本阶段目标与工业痛点**

从“能读写寄存器”升级为“寄存器语义可信”。工业痛点集中在三处：① 现场设备对只读区/空洞区/保留区的越界访问处理不统一，误写会直接改坏设备参数；② 32 位量（累计流量、编码器计数）被拆成两个 16 位寄存器，主站读到“高字新、低字旧”的撕裂值；③ 同一 32 位数，不同厂商有 `ABCD/CDAB/BADC/DCBA` 四种排列。

**② 具体改动**

- 16 个保持寄存器分区：`0x0000–0x0005` 读写参数区、`0x0006–0x0007` 只读 32 位计数器、`0x0008–0x000B` 空洞、`0x000C–0x000E` 状态区、`0x000F` 命令区。
- 写前范围校验：只读区/空洞/跨区写 → 异常 `02`（原值不变）；`ENABLE>2`、`PERIOD=0`、`THRESHOLD>1000`、`HEARTBEAT=0` → 异常 `03`（原值不变）；FC10 先全量预校验再提交。
- `TIM4` 50 kHz 更新中断自增 32 位计数器；从站 `MbCounter_Snapshot()` 用 `PRIMASK` 临界区一次读全 32 位；协议层一次请求只调用一次快照钩子，再拆成 `HR6/HR7`。
- `modbus_codec.c` 提供纯 C、零 STM32 依赖的 `ABCD/CDAB/BADC/DCBA` 编解码（`uint32/int32/float` 及寄存器对版本）。
- `MbPort_FlushRx()`：主站每次发送前丢弃超时/迟到残帧，避免 `ready_len` 永久占住发送路径。
- `HR15` 命令寄存器：`0x00F4` 置故障（后续请求返回 04）、`0x0000` 清除；故障态仅放行“清除”命令，保证可远程恢复。

**③ 踩过的坑与修法**

| 坑 | 现象 | 定位与修法 |
|---|---|---|
| “`torn=0`”可能是假通过 | 计数器根本没在跑，读到的值不变自然也“不撕裂” | 压测同时统计**低位进位次数** `crossings`：115200 为 56 次、9600 为 47 次，证明真的跨过 `0x0000FFFF→0x00010000` |
| 一次请求读两次计数器 | 高字与低字来自不同时刻 | 协议层把 32 位值锁存到局部变量后再拆分；MCU 侧临界区读取；Host 用对抗钩子验证“单请求单快照” |
| 残帧堵死主站发送 | 超时后 `ready_len` 不归零，后续帧发不出去 | 每次发送前 `MbPort_FlushRx()`，把“迟到帧”与“新请求”隔离 |
| 多写产生部分写入 | 非法值出现在后半段 | FC10 全量预校验后再提交，失败整帧拒绝、不落盘 |
| 压测被 OLED 刷新拖慢 | 主循环阻塞导致压测节拍不稳 | 新增 `BSP_MODBUS_SLAVE_UI` 开关，压测固件关闭 OLED 刷新 |

**④ 量化结果与证据**

| 档位 | 21 步 | 压测 | 撕裂 | 进位 | 字节序 |
|---|---|---|---|---|---|
| 115200 8E1 | 21/21，`fail_mask=0` | 10,000 次，`stress_errors=0` | `torn_reads=0` | 56 | 12/12，`codec_errors=0` |
| 9600 8E1 | 21/21，`fail_mask=0` | 2,000 次，`stress_errors=0` | `torn_reads=0` | 47 | 12/12，`codec_errors=0` |

- 资源：Debug 29,240 B / 4,888 B（44.62% / 23.87%），Release 17,536 B / 4,880 B（26.76% / 23.83%）；`g_mb_stats` 112 B。
- 异常 04 首次在真实总线上打通：`HR15=0x00F4` 置位 → 读回 04 → `0x0000` 清除后恢复。
- 证据：[stage4/README.md](hw_verify/stage4/README.md) §3、§4、§7；[summary_115200.csv](hw_verify/stage4/summary_115200.csv)、[summary_9600.csv](hw_verify/stage4/summary_9600.csv)、[register_map.csv](hw_verify/stage4/register_map.csv)、[resources.csv](hw_verify/stage4/resources.csv)。

---

### 1.4 Stage 5：4 逻辑从站与主站抗雪崩调度

**① 本阶段目标与工业痛点**

工业现场最典型的故障不是“全断”，而是**单点离线拖垮整条总线**：主站每轮都去等一个 150 ms 超时的坏节点，健康节点的吞吐被拖到不足一半；同时报警/联锁这类高优先级写请求被周期读“饿死”。只有两块实体板，所以用“单板 4 逻辑从站 + 主站非阻塞调度器”复现多节点语义。

**② 具体改动**

- 从站侧 4 逻辑站号路由器：`0x01` 健康、`0x02` 延迟回复 + 周期 Busy、`0x03` 在线/静默、`0x04` 坏 CRC / 错站号；`0x00` 广播写遍历在线节点、零回复。每节点独立寄存器映射（默认 HR1 = 10/20/30/40，便于验证不串台）。
- 主站侧纯 C 非阻塞调度器：高优写队列（深度 8）、周期读轮询表、每节点 `ONLINE/OFFLINE` 健康状态、连续 3 次失败判离线、退避阶梯 **500/1000/2000/4000 ms** 封顶、探活成功立即回在线、5 ms 帧间隔保护。
- 坏 CRC / 错站号只归因到**当前事务的站号**；队列在事务启动时弹出，失败也正常完成，不残留。
- `MbStats` 尾部追加 16 个 `sched_*` 字段，历史 112 B 偏移不变，`sizeof==176`。

**③ 踩过的坑与修法**

| 坑 | 现象 | 定位与修法 |
|---|---|---|
| 离线节点每轮 150 ms 超时 | 0x01 在 10 s 内只成功 41 次（40.5%） | 引入指数退避：连续 3 败转离线，按 0.5/1/2/4 s 探活；恢复后 99 次（98.0%） |
| 高优写无法“打断”当前事务 | 最大等待 64 ms，超过注入口径 | 明确语义为“当前事务结束后立即插队”，不承诺抢占正在收发的帧；64 ms 正好落在 0x02 的 60 ms 延迟回复尾巴上 |
| 坏帧污染健康节点统计 | 0x01 的失败计数被 0x04 的坏包带高 | CRC/站号错按事务站号归因，`sched_bad_crc` / `sched_bad_unit` 独立计数；0x01 全程 `node_fail=0` |
| 写队列残留 | 失败事务后队列水位不降 | 队列在事务启动时弹出并保证完成路径；结束时 `queue_left=0` |
| 主站先启动跨过从站复位窗口 | 早期配置命令丢一次（实测 1 次） | 改为“先烧从站、后烧主站”；该限制保留在文档中，不隐藏 |

**④ 量化结果与证据（MB-E1 / MB-E2）**

| 10 s 窗口 | 0x01 成功 | 0x02 | 0x03 | 0x04 | 保持率 |
|---|---:|---:|---:|---:|---:|
| 全在线基线 | 101 | 101 | 101 | 101 | 100% |
| 0x03 离线、关闭退避 | 41 | 41 | 0 | 41 | **40.5%** |
| 0x03 离线、开启退避 | 99 | 99 | 0 | 99 | **98.0%**（目标 ≥85%） |

- 恢复：`recover_ok=1`，首次探活成功 **3104 ms**（≤ 4 s 封顶）。
- 高优写：21 次入队、20 次完成，20/20 观察到插队，最近 44 ms、最大 64 ms、平均 32 ms。
- 畸形包：坏 CRC 拦截 6、错站号拦截 6、Busy 异常 11；0x01 三窗口 46/45/45 次成功、0 失败、无死锁。
- 广播：1 帧 `0x00/FC06/HR1=42`，从站 `broadcast_writes=4`，4 节点 HR1 均读回 `0x002A`，主站零回复。
- 资源：Debug 29,292 B / 4,960 B（44.70% / 24.22%），Release 17,564 B / 4,952 B（26.80% / 24.18%）；`g_mb_stats` 176 B。
- 证据：[stage5/README.md](hw_verify/stage5/README.md) §3；[mb_e1_compare.csv](hw_verify/stage5/mb_e1_compare.csv)、[phase_results.csv](hw_verify/stage5/phase_results.csv)、[summary_115200.csv](hw_verify/stage5/summary_115200.csv)、[resources.csv](hw_verify/stage5/resources.csv)。

---

### 1.5 Stage 6：FC08 诊断、RTT 直方图、安全改参与 IWDG 自救

**① 本阶段目标与工业痛点**

现场排障最怕“设备说它好的，但你说不清它好在哪”。本阶段补齐四类可观测/可恢复能力：① 标准 FC08 诊断，让任何第三方主站能读到帧计数与错误计数；② RTT 不能只有平均值，要有分位数；③ 远程改波特率/站号必须防变砖；④ 主循环卡死要能自愈并留下复位证据。

**② 具体改动**

- FC08 标准子功能：`0x0000` 回显，`0x000A` 清计数，`0x000B` 总线消息数，`0x000C` 通信错误数，`0x000D` 异常错误数，`0x000E` 从站消息数，`0x000F` 无回复数；另加厂商扩展 `0x00F0` 单帧返回 7 个 **32 位**计数，解决标准子功能 16 位截断问题。
- 80 桶 `uint32_t` RTT 直方图：0–6.4 ms 每 100 µs 一桶、6.4–14.4 ms 每 1 ms、14.4–78.4 ms 每 8 ms；`p50/p99` 取桶上沿。
- 改参守护状态机 `IDLE → PENDING → TRIAL → COMMITTED`：FC06 写入目标 → 先回确认帧 → TX 完成且 UART 空闲后应用新参数 → 开 7000 ms 试用窗 → 新参数下收到 `CFG_COMMIT=0xA5C3` 则落盘，超时自动回滚旧参数。
- Flash 末页 `0x0800FC00`（1 KiB）配置镜像：magic `MBC6`、CRC16、unit、baud；擦写只在主循环、确认回帧发送完成且 UART 空闲后执行。
- IWDG 标称 1400 ms（LSI 40 kHz，PR=64，RLR=874）；上电先锁存 `RCC->CSR` 再 `RMVF`；`DBGMCU_CR_DBG_IWDG_STOP` 防止 SWD halt 误复位；BKP_DR1 跨复位累计 IWDG 次数。
- `MbStats` 追加 22 个字段（偏移 176..260），`sizeof==264`。

**③ 踩过的坑与修法**

| 坑 | 现象 | 定位与修法 |
|---|---|---|
| 复位原因丢失 | 先清 `RMVF` 再读 `RCC->CSR`，`IWDGRSTF` 永远读不到 | 上电最早期 `MbWdg_LatchResetCause()`：先读 CSR 再清标志；实测 `RCC->CSR=0x24000000` → 映射 `0x09`（IWDG+PIN） |
| SWD halt 触发看门狗 | 调试采样时板子莫名复位 | 置 `DBGMCU_CR_DBG_IWDG_STOP`，halt 时冻结 IWDG |
| Flash 擦写时机破坏回帧 | 在中断里/回帧前擦页会丢确认帧 | 只在主循环、确认帧 TX 完成且 UART 空闲后擦写 |
| p50/p99 被当成精确值 | 显示 4800 µs 而 max 只有 4719 µs | 文档明确 p50/p99 是 100 µs 桶上沿；精确极值单独给 `min/max` |
| 标准 FC08 计数溢出 | 长跑超过 65,535 后截断 | 标准子功能按规范保留 16 位；长跑绝对计数用 `0x00F0` 的 32 位快照对账 |
| 卡死注入没有观测点 | 无法证明“真的复位了” | `HR0F=0x00DD` 冻结主循环；主站观察 11 次超时后从站复位重连，`rst_iwdg=1` |

**④ 量化结果与证据**

| 实验 | 结果 |
|---|---|
| MB-HL2 FC08 一致性 | 注入 5 CRC + 3 广播 + 2 异常：`frames_rx` +11、`crc_errors` +5、`exception_replies` +2、`requests` +6、`no_response` +3、`broadcast_writes` +3，全部等于预期；最终快照与 SWD `g_mb_stats` 均为 **25734**，100% 一致 |
| MB-E3 不确认回滚 | 115200→9600 后 7 s 窗内不确认，**7146 ms** 自动回滚；窗口内 42 次超时 |
| MB-E3 确认生效 | 9600 下确认后 10/10 轮询成功，`state=COMMITTED`、`baud=9600` |
| MB-E3 复位保持 | 9600 下 IWDG 复位后 `cfg_loaded=1`，仍以 9600 应答 |
| MB-HL4 IWDG | 卡死后 **1994 ms** 恢复首帧；`rst_cause=0x09`；`rst_iwdg=1` |
| MB-HL1 稳态 | 180004 ms、**25,715 帧**、142.85 fps；超时/CRC/串口错/t1.5 违规 = 0 |
| RTT | min 4686 / p50 4800 / p99 4800 / max 4719 µs（p50/p99 为桶上沿） |

- 资源：Debug V1.0 34,668 B / 5,544 B（52.90% / 27.07%），Release 20,348 B / 5,536 B（31.05% / 27.03%）；`g_mb_stats` 264 B。
- 证据：[stage6/README.md](hw_verify/stage6/README.md)；[summary.csv](hw_verify/stage6/summary.csv)、[fc08_consistency.csv](hw_verify/stage6/fc08_consistency.csv)、[e3_timeline.csv](hw_verify/stage6/e3_timeline.csv)、[iwdg_recovery.csv](hw_verify/stage6/iwdg_recovery.csv)、[steady_rtt.csv](hw_verify/stage6/steady_rtt.csv)、[resources.csv](hw_verify/stage6/resources.csv)。

---

### 1.6 V1.0-RC：工业就绪收口

**① 本阶段目标与工业痛点**

Stage 6 的守护状态机有个真实语义漏洞：试用窗内再发一次改参，`FC06` 回显“写成功”，但内部 `MbParam_Request` 已拒绝——主站会误以为自己改成了。工业现场远程改参必须**用异常码明确拒绝**，而不是靠回显骗人。同时补上 19200 bps 这个 Modbus 规范的定时分界点，并把点表收敛为单一数据源。

**② 具体改动**

- `MbDevice` 尾部新增 `cfg_busy`；FC06 派发层对 `PENDING/TRIAL` 窗口内重复写 `HR0x18`（波特率）/`HR0x19`（站号）/`HR0x1B`（恢复出厂）直接返回 **异常 `0x06`**，目标寄存器不落、待执行命令不清；`HR0x1A`（确认）仍放行。
- `cfg_busy` 在命令入队后**立即**置位（不等下一轮 service），把 PENDING 微窗口也挡住。
- `Mb_TimingForBaud()` 成为 T1.5/T3.5 唯一计算源：`baud > 19200` 用固定 750/1750 µs + 1 字符保护（实际 846/1846 µs），`≤19200` 走 1.5/3.5 字符时间（19200：860/2006 µs；9600：1719/4011 µs）。
- 单一数据源点表：`tools/regmap.json`（4 分区 52 条目、8 个边界宏、版本/默认值/三档定时）→ `tools/regmap_gen.py` 生成 `BSP/Inc/modbus_regmap_gen.h` 与 `docs/protocol_regmap.md`；`--check` 双向校验 JSON、`modbus.h`、生成文件三者一致。
- Stage 6 主站脚本扩展到 0x06 重复改参、站号 1→2 不确认回滚、站号 2 确认 + 复位保持、恢复出厂回站号 1、19200 提交 + 1200 帧读写 + 恢复 115200。
- Stage 5 用终版代码做双板回归。

**③ 踩过的坑与修法**

| 坑 | 现象 | 定位与修法 |
|---|---|---|
| FC06 回显成功但内部拒绝 | 主站误判改参成功 | 在派发层返回 `0x06`，不动目标寄存器；Host 与总线双验证 |
| PENDING 微窗口仍可绕过 | 命令刚入队、下一轮 service 前插入第二帧 | `cfg_busy` 在设备层入队即置位，不依赖状态机轮询 |
| 两处 T1.5/T3.5 计算会漂移 | 端口层与协议层各算一份 | 收敛到 `Mb_TimingForBaud()` 单一函数，Host 断言 9600/19200/38400/115200 四档值 |
| 演示的 7 s 与实际观测不符 | 回滚观测 6805 ms，因为计时起点是“重复请求”而不是“首次写入” | 文档明确：距首次写入约 7.1 s；以 SWD 实测 6805 ms 为准 |
| 点表三处手工同步易漂移 | 头文件宏、文档表、生成头各说各话 | `regmap_gen.py --check` 作为构建门禁，不一致直接非 0 退出 |

**④ 量化结果与证据（V1.0 最终口径）**

| 项目 | 结果 |
|---|---|
| 0x06 忙拦截 | TRIAL 内重复改参返回异常 06（`code=6`）；站号仍 2、状态 TRIAL；`COMMIT` 仍放行 |
| 站号 1→2 不确认 | **6805 ms** 回滚，40 次轮询超时后以站号 1 恢复，`rollbacks≥1` |
| 站号 1→2 确认 | 10/10 站号 2 轮询成功，`COMMITTED` |
| 站号复位保持 | IWDG 卡死后 **1876 ms** 以站号 2 恢复，`cfg_loaded=1`、`rst_cause=0x09` |
| 恢复出厂 | 站号 2 下发 `0x5AFE` → 10/10 回到站号 1，Flash 末页 `unit=1, baud=115200` |
| 19200 8E1 | `BRR=0x753`、`ARR=0x7D5`、T1.5=**860 µs**、T3.5=**2006 µs**；1200 帧（600 FC03 + 600 FC06）0 失败/超时/CRC/串口错/t1.5 违规；恢复 115200 成功 |
| Stage 5 终版回归 | 全在线 101 → 无退避 41（40.5%）→ 开退避 **100（99.0%）**；0x03 恢复 **3056 ms**；高优写 20/20 插队，最大 56 ms、平均 24 ms；0x01/0x02 `fail=0`、队列残留 0；广播 4 节点生效 |
| Stage 6 既有项回归 | FC08 快照 26936 与 SWD 一致、`mismatch=0`；回滚 7146 ms；IWDG 1994 ms；180004 ms / 25715 帧 / 142.85 fps；RTT max 4718 µs |
| 资源 | Debug 34,860 B / 5,544 B（53.19% / 27.07%），Release 20,460 B / 5,536 B（31.22% / 27.03%）；`g_mb_stats` 264 B |
| 测后恢复 | 两板回写测试前 128 KiB 备份，`Verified OK`，回读 `cmp` 逐字节一致 |

- 证据：[v1_0_rc/README.md](hw_verify/v1_0_rc/README.md)；[summary.csv](hw_verify/v1_0_rc/summary.csv)、[resources.csv](hw_verify/v1_0_rc/resources.csv)、[unit_change.csv](hw_verify/v1_0_rc/unit_change.csv)、[baud_19200.csv](hw_verify/v1_0_rc/baud_19200.csv)、[stage5_regress.csv](hw_verify/v1_0_rc/stage5_regress.csv)、[result_audit.log](hw_verify/v1_0_rc/raw/result_audit.log)。

---

## 2. 全量量化指标汇总

### 2.1 协议与功能覆盖

| 能力 | 覆盖 | 实测位置 |
|---|---|---|
| 功能码 | FC01/02/03/04/05/06/08/0F/10 | Host + 双板总线 |
| 异常码 | 01–04 实测；05 预留（Acknowledge）；06 忙拦截实测 | Host + 双板总线 |
| 广播 | `0x00` 写零回复，4 逻辑节点生效 | Stage 3 / Stage 5 / RC |
| ADU 边界 | 4..256 B | Host |
| 字节序 | `ABCD/CDAB/BADC/DCBA`，12/12 | Host + 双板 115200/9600 |
| 32 位快照 | 单请求单快照，`torn=0` | 10,000 / 2,000 次压测 |
| 诊断 | FC08 `0x0000`/`0x000A~0x000F` + `0x00F0` 32 位快照 | 双板总线 |
| 改参守护 | `IDLE→PENDING→TRIAL→COMMITTED`，7000 ms 窗 | 双板总线（波特率 + 站号） |

### 2.2 稳定性与延迟

| 指标 | 值 | 条件 |
|---|---|---|
| 稳态时长 / 帧数 | 180004 ms / 25,715 帧 | 115200，180 s |
| 稳态帧率 | 142.85 fps | 同上 |
| 超时 / CRC / 串口错 / t1.5 | 0 / 0 / 0 / 0 | 同上 |
| RTT min / p50 / p99 / max | 4686 / 4800 / 4800 / 4718 µs | V1.0-RC（Stage 6 首轮 max 4719 µs） |
| 直方图溢出 | 0 | 同上 |
| 19200 连续读写 | 1200 帧零错 | 600 FC03 + 600 FC06 |
| 测后板卡恢复 | 逐字节一致 | 128 KiB 全片镜像 |

### 2.3 调度与抗雪崩

| 指标 | Stage 5 首轮 | V1.0-RC 终版 |
|---|---:|---:|
| 全在线 0x01 / 10 s | 101 | 101 |
| 离线无退避 | 41（40.5%） | 41（40.5%） |
| 离线开退避 | 99（98.0%） | 100（99.0%） |
| 0x03 恢复 | 3104 ms | 3056 ms |
| 写插队 | 20/20 | 20/20 |
| 写等待 最大 / 平均 | 64 / 32 ms | 56 / 24 ms |
| 队列残留 | 0 | 0 |
| 广播生效节点 | 4 | 4 |

### 2.4 统计体与资源演进

| 阶段 | `g_mb_stats` | Debug Flash / RAM | Release Flash / RAM |
|---|---:|---|---|
| Stage 3 | 88 B | 27,932 / 4,832 B（42.62% / 23.59%） | 17,092 / 4,824 B（26.08% / 23.55%） |
| Stage 4 | 112 B | 29,240 / 4,888 B（44.62% / 23.87%） | 17,536 / 4,880 B（26.76% / 23.83%） |
| Stage 5 | 176 B | 29,292 / 4,960 B（44.70% / 24.22%） | 17,564 / 4,952 B（26.80% / 24.18%） |
| Stage 6 | 264 B | 34,668 / 5,544 B（52.90% / 27.07%） | 20,348 / 5,536 B（31.05% / 27.03%） |
| **V1.0-RC** | **264 B** | **34,860 / 5,544 B（53.19% / 27.07%）** | **20,460 / 5,536 B（31.22% / 27.03%）** |

> 全面板卡 profile（Stage 6 从站/主站、Stage 5 从站/主站）见 [v1_0_rc/resources.csv](hw_verify/v1_0_rc/resources.csv)。字段偏移冻结规则：`requests/responses/errors` 永久在 0/4/8，新增字段只追加尾部并由 `_Static_assert(offsetof(...))` 固定。

### 2.5 定时参数（实测回读）

| 波特率 | BRR | TIM3 ARR | T1.5 | T3.5 |
|---|---:|---:|---:|---:|
| 115200 | `0x0139` | `0x735` | 846 µs | 1846 µs |
| 19200 | `0x753` | `0x7D5` | 860 µs | 2006 µs |
| 9600 | `0xEA6` | `0xFAA` | 1719 µs | 4011 µs |

---

## 3. 关键排坑清单

| # | 坑 | 根因 | 修法与证据 |
|---:|---|---|---|
| P-01 | USART1 手动 DE 链路 3/21 通过 | 从站 `PA10` 悬空无外部驱动，零字节到达 | 不猜接线，改 USART2 + 自动流向模块；`bus_link_diag_round2.csv` |
| P-02 | 主机无串口适配器 | 无 `/dev/ttyUSB*`，无 USB-TTL | TTL FC03 记 `BLOCKED`，全部证据走双板 SWD |
| P-03 | 异常 04 总线无注入源 | 主站脚本无远端故障钩子 | Stage 4 用 `HR15=0x00F4` 命令注入，21/21 |
| P-04 | 统计结构改字段就错位 | 旧工具按偏移硬读 | 前三字段冻结 + 尾部追加 + `offsetof` 断言 |
| P-05 | `torn=0` 可能是假通过 | 计数器未运行 | 同时统计 `crossings`=56/47 |
| P-06 | 32 位量被拆开读 | 高低字两次采样 | 单请求单快照 + `PRIMASK` 临界区 |
| P-07 | 残帧堵死主站发送 | `ready_len` 永久占用 | `MbPort_FlushRx()` 每次发送前清残帧 |
| P-08 | 单点离线拖垮总线 | 每轮等满 150 ms 超时 | 指数退避 500/1000/2000/4000 ms，保持率 40.5%→98.0%/99.0% |
| P-09 | 高优写被周期读饿死 | 无优先级队列 | 高优写队列 + 事务结束插队，20/20 |
| P-10 | 坏包污染健康节点 | 失败计数未归因 | 按事务站号归因，`sched_bad_crc`/`sched_bad_unit` 独立计数 |
| P-11 | FC06 回显成功但改参被拒 | 拒绝发生在回显之后 | 派发层直接回异常 `0x06`，PENDING 也覆盖 |
| P-12 | PENDING 微窗口绕过 0x06 | 状态位靠下一轮 service 才置位 | 设备层入队即置 `cfg_busy` |
| P-13 | 复位原因读不到 | 先 `RMVF` 后读 CSR | 上电最早期先锁存 CSR，`0x24000000`→`0x09` |
| P-14 | SWD halt 触发 IWDG | 调试停核看门狗继续跑 | `DBGMCU_CR_DBG_IWDG_STOP` |
| P-15 | Flash 擦写丢确认帧 | 擦页发生在回帧前/中断内 | 回帧 TX 完成 + UART 空闲后主循环擦写 |
| P-16 | 改参计时口径不一致 | 6805 ms 从重复请求起算、约 7.1 s 从首次写入起算 | 文档统一写明两个起点 |
| P-17 | T1.5/T3.5 两处实现漂移 | 端口层与协议层各算一份 | `Mb_TimingForBaud()` 单一计算源 + Host 四档断言 |
| P-18 | 点表三处手工同步 | 头文件/文档/宏各自维护 | `regmap_gen.py --check` 门禁 |

---

## 4. 原始证据索引

| 目录 | 内容 | 入口 |
|---|---|---|
| `docs/hw_verify/ttl_fc03/` | 早期 TTL FC03 尝试（`BUS BLOCKED` 原始依据） | [README](hw_verify/ttl_fc03/README.md) |
| `docs/hw_verify/stage3/` | RTU 协议核、功能码、USART1 失败与 USART2 首通 | [README](hw_verify/stage3/README.md) |
| `docs/hw_verify/stage4/` | 寄存器分区、原子快照、字节序、异常 04 补齐 | [README](hw_verify/stage4/README.md) |
| `docs/hw_verify/stage5/` | 4 逻辑从站、调度器、MB-E1/MB-E2、写插队 | [README](hw_verify/stage5/README.md) |
| `docs/hw_verify/stage6/` | FC08、RTT 直方图、安全改参、IWDG、180 s 稳态 | [README](hw_verify/stage6/README.md) |
| `docs/hw_verify/v1_0_rc/` | 0x06、站号改参、19200、Stage 5 终版回归、最终资源 | [README](hw_verify/v1_0_rc/README.md) |

各目录下 `raw/` 为 OpenOCD/SWD 原始输出，CSV 为归档量化表；`v1_0_rc/raw/result_audit.log` 是用 `tools/hw/v10rc_audit.py` 对全部 SWD 结果与 CSV 列数的自动复核（`AUDIT PASS`）。协议点表见 [protocol_regmap.md](protocol_regmap.md)，接线与寄存器说明见 [modbus_rtu.md](modbus_rtu.md)。

---

## 5. 验证口径与边界

- **`HOST PASS`** 只代表纯 C 协议核 / 路由 / 调度 / 改参状态机在主机侧通过，不等于固件可运行。
- **`BUILD PASS`** 只代表 Debug/Release 等 profile 编译链接通过、资源在护栏内，不等于总线可用。
- **`BUS PASS`** 只代表 `1-3.2` / `1-3.3` 双板 `PA2/PA3` + 自动流向模块的桌面短线环境；场景外的外推不作承诺。
- **`TARGET LOOPBACK PASS`** 是主站引擎与本地从站在同一 MCU 内的软件闭环，绕过 UART 与物理总线，不能单独记为 `BUS PASS`。
- **`NOT TESTED`** 一律显式写出，不用“应该可以”“预计通过”替代。
- 本文与 [README.md](../README.md)、Obsidian《项目研发档案》《架构逻辑与技术细节》共用同一组数字；任何一处改动需四处同步。

---

## 6. 封盘复核记录（2026-12-13 21:00 前后，本轮）

封盘文档写完后，对本目录代码做了一次只读复核，确认“文档封盘”与“代码状态”一致：

| 复核项 | 命令 | 结果 |
|---|---|---|
| 点表一致性 | `python3 tools/regmap_gen.py --check` | `REGMAP CHECK PASS`，exit 0 |
| Host 单测 | 按 §README 的 7 源文件 + `tests/host/test_modbus.c` 编译并运行 | `Modbus RTU host tests PASS`，exit 0 |
| Debug 增量构建 | `cmake --build --preset Debug` | 0 error；RAM 5,544 B（27.07%）、FLASH 34,860 B（53.19%） |
| Release 增量构建 | `cmake --build --preset Release` | 0 error；RAM 5,536 B（27.03%）、FLASH 20,460 B（31.22%） |
| 统计体符号 | `arm-none-eabi-nm -S` | Debug `0x20000728 00000108 B g_mb_stats`；Release `0x20000720 00000108 B g_mb_stats` |
| 源码冻结 | 检查 `BSP/`、`Core/`、`tests/`、`CMakeLists.txt` 修改时间 | 本轮无任何源码改动 |
| 链接自检 | 脚本解析本轮 2 份仓库 Markdown（README、总台账）+ 3 份 Obsidian Markdown（档案、技术细节、规范）的相对链接与 wikilink | 70 条链接，0 断链 |

> 本轮只改文档/归档，不触碰固件源码；上述构建为增量构建，未新增/修改任何 `.c/.h`。
