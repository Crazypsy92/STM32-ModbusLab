# Stage 5：4 逻辑从站、非阻塞异步主站调度与离线抗雪崩实测

- 记录时间：2026-12-13 14:16–14:56（Asia/Shanghai）
- 工程：`/home/mythepsy92/program/Cube_MX/Cmake/STM32F103C8T6/Agreement/ModbusLab`
- 总线：双板 USART2 `PA2=TX` / `PA3=RX` → 自动流向 TTL↔RS485 模块（无 DE/RE），`1-3.2` 从站、`1-3.3` 主站，115200 8E1
- 结论：`HOST PASS` / `BUILD PASS` / `BUS PASS`（115200 双板实测）；9600 及其它波特率本轮 `NOT TESTED`

---

## 1. 结果分栏

| 项目 | 状态 | 证据 |
|---|---|---|
| Host 单测（GCC `-Werror` + ASan/UBSan） | **HOST PASS**，0 error / 0 warning | `raw/host_build.log`、`raw/host_run.log` |
| Debug / Release 全量构建 | **BUILD PASS**，0 error；仅 `oled_data.c` 2 条历史 `-Wmissing-braces` | `raw/build_debug.log`、`raw/build_release.log`、`raw/build_slave_115200.log`、`raw/build_master_115200.log` |
| Stage 5 从站（4 逻辑站号） | **BUILD PASS**，Flash 42.28% / RAM 25.12% | `raw/build_slave_115200.log` |
| Stage 5 主站（调度器实验） | **BUILD PASS**，Flash 42.28% / RAM 25.70% | `raw/build_master_115200.log` |
| 双板 115200 8E1：MB-E1 离线抗雪崩 | **BUS PASS**：全在线基线 101 次/10 s，无退避 41 次（40.5%），开启退避 99 次（98.0%，目标 ≥85%） | `raw/swd_master_115200.log`、`raw/swd_slave_115200.log`、`mb_e1_compare.csv` |
| 双板 115200 8E1：0x03 恢复在线 | **BUS PASS**：`recover_ok=1`，首次探活成功耗时 **3104 ms**（≤ 4 s 退避上限） | 同上 |
| 双板 115200 8E1：高优写插队 | **BUS PASS**：20/20 次写观察到 `sched_write_bypass`，最大等待 64 ms，平均 32 ms | 同上 |
| 双板 115200 8E1：MB-E2 慢节点/畸形包 | **BUS PASS**：坏 CRC 6、错站号 6、Busy 11；0x01 三窗口 46/45/45 次成功，0 失败，无死锁、无队列泄漏 | 同上 |
| 双板 115200 8E1：0x00 广播静默写 | **BUS PASS**：1 帧广播，4 个在线节点 `HR1=42`，主站零回复 | `raw/swd_slave_115200.log`（`SLAVE-HR1`） |
| Stage 4 回归（当前代码） | **BUS PASS**：21/21、fail_mask=0；200 次 `HR6/HR7` 压测 `torn=0`、crossings=1 | `raw/swd_regress_master.log`、`raw/swd_regress_slave.log` |
| Stage 5 9600 / 其它波特率 / 长线 / EMI | **NOT TESTED** | 见 §7 |
| 测后恢复 | 两块板均回写测试前 128 KiB 全片备份，Verify OK | `raw/restore_132.log`、`raw/restore_133.log` |

> `HOST PASS` 只代表纯 C 协议、路由与调度状态机通过；`BUS PASS` 只代表本次 115200 桌面短接线双板环境，不替代长线、终端偏置、电气时序与工业 EMI 验证。

---

## 2. 核心代码变更与接口

### 2.1 文件清单

| 文件 | 变更 |
|---|---|
| `BSP/Inc/modbus.h` | 新增异常码 `MB_EX_ACKNOWLEDGE(05)`、`MB_EX_SLAVE_BUSY(06)`；`MbStats` 尾部追加 16 个 Stage 5 调度字段（`sched_*`），历史 112 B 字段顺序与偏移不变 |
| `BSP/Inc/modbus_sched.h`、`BSP/Src/modbus_sched.c` | 新增纯 C、零 STM32 依赖的非阻塞调度器：高优写队列、周期读轮询表、每节点健康状态、指数退避、坏帧归因、帧间隔 |
| `BSP/Inc/modbus_router.h`、`BSP/Src/modbus_router.c` | 新增纯 C 4 逻辑从站路由器：0x01 健康 / 0x02 延迟+Busy / 0x03 在线/静默 / 0x04 坏 CRC+错站号；广播写；命令注入 |
| `BSP/Src/modbus_device.c` | `BSP_MB_MULTI_SLAVE=1` 时切换 4 节点路由器，支持延迟回复队列、SWD 可写配置 `g_mbrtr_cfg`、原始/分节点计数；单节点路径保持原行为 |
| `BSP/Inc/modbus_stage5.h`、`BSP/Src/modbus_stage5.c` | 新增 Stage 5 主站实验：10 s 全在线基线 → 无退避 → 开退避 → 0x03 恢复 → 写插队 → 坏 CRC → 错站号 → Busy → 清理+广播；结果全部暴露为 SWD 可读全局 |
| `BSP/Src/modbus_test.c` | 仅在 `BSP_MB_SCHED_TEST=0` 时编译 Stage 4 21 步脚本；Stage 5 主站不链接旧脚本 |
| `Core/Src/main.c` | `BSP_MB_SCHED_TEST=1` 时调用 `Mb5_Init()/Mb5_Poll()`；否则保持 `MbTest_*` / `MbApp_*` |
| `CMakeLists.txt` | 加入 `modbus_sched.c`、`modbus_router.c`、`modbus_stage5.c`；新增 `BSP_MB_MULTI_SLAVE`、`BSP_MB_SCHED_TEST` 选项与互斥检查 |
| `tests/host/test_modbus.c` | 新增路由器 4 节点、广播、命令注入测试；新增调度器写插队、退避阶梯/恢复、坏 CRC/错站号隔离、队列上限测试；`g_mb_stats` 偏移断言扩展到 `sizeof==176` |
| `tests/host/README.md` | 更新 Host 构建命令与覆盖范围 |

### 2.2 调度器 API（`modbus_sched.h`）

```c
void MbSched_Init(MbSched *s, MbMaster *m, const MbTransport *tr,
                  void *ctx, uint32_t now_ms);
void MbSched_SetPollPeriod(MbSched *s, uint32_t period_ms);
void MbSched_SetFrameGap(MbSched *s, uint32_t gap_ms);      /* t3.5 保护 */
void MbSched_SetBackoffEnabled(MbSched *s, int enabled);    /* 实验开关 */
int  MbSched_AddNode(MbSched *s, uint8_t unit, uint32_t now_ms);
int  MbSched_AddPoll(MbSched *s, uint8_t unit, uint8_t fc,
                     uint16_t addr, uint16_t qty, uint32_t now_ms);
int  MbSched_PostWrite(MbSched *s, uint8_t unit, uint8_t fc,
                       uint16_t addr, uint16_t qty,
                       const uint16_t *values, uint32_t now_ms);
int  MbSched_Poll(MbSched *s, uint32_t now_ms);            /* 非阻塞泵 */
int  MbSched_PendingWrites(const MbSched *s);
void MbSched_ForceNodeOnline(MbSched *s, uint8_t unit, uint32_t now_ms);
```

调度规则：

1. 每次事务结束，先检查高优写队列；只要队列非空，就在当前事务结束后立即发写，即使周期读已到期。`sched_write_bypass` 记录“写启动时至少有一个轮询已到期”的次数。
2. 每节点维护 `ONLINE/OFFLINE`、连续失败、退避档位；连续 3 次失败判 `OFFLINE`，探活间隔 `500 ms → 1 s → 2 s → 4 s` 封顶；探活成功立即回 `ONLINE` 并恢复周期。
3. CRC/站号错只归因到当前事务的站号；队列在事务启动时弹出，失败也会正常完成，不会残留。

### 2.3 路由器 API（`modbus_router.h`）

```c
void   MbRouter_Init(MbRouter *r, const uint8_t units[4]);
void   MbRouter_DefaultConfig(volatile MbRouterConfig *cfg);
size_t MbRouter_Process(MbRouter *r, const volatile MbRouterConfig *cfg,
                        const uint8_t *rx, size_t len,
                        uint8_t tx[MB_RTU_MAX_ADU], MbRouterReply *reply);
int    MbRouter_ControlFrame(MbRouter *r, volatile MbRouterConfig *cfg,
                             const uint8_t *rx, size_t len,
                             uint8_t tx[MB_RTU_MAX_ADU], size_t *out_len);
int    MbRouter_Command(MbRouter *r, volatile MbRouterConfig *cfg, uint16_t cmd);
```

- `MbRouterReply` 返回 `silent / bad_crc / wrong_unit / busy / delay_ms / node`，设备层据此延迟发送或注入坏包。
- 广播 `0x00` 写：遍历所有在线节点执行，零回复；离线 0x03 不执行。
- 命令注入寄存器 `MB_RTR_CMD_REG=0x00F0`：支持广播（零回复）和单播（回显 FC06），主站实验使用单播确认路径。
- SWD 可直接改写 `g_mbrtr_cfg`（`node2_delay_ms`、`node2_busy_every`、`node3_online`、`node4_bad_crc`、`node4_wrong_unit`、`node4_wrong_unit_id`）。

### 2.4 `g_mb_stats` 追加字段

历史字段保持 `requests@0`、`responses@4`、`errors@8`，Stage 5 只追加：

| 偏移 | 字段 | 含义 |
|---|---|---|
| 112 | `sched_polls_ok` | 周期读正常回复 |
| 116 | `sched_polls_fail` | 周期读失败/异常 |
| 120 | `sched_writes_ok` | 高优写完成 |
| 124 | `sched_writes_fail` | 高优写失败 |
| 128 | `sched_write_bypass` | 写插入到已到期轮询之前 |
| 132 | `sched_write_latency_last_ms` | 最近一次写 enqueue→完成 |
| 136 | `sched_write_latency_max_ms` | 最大写等待 |
| 140 | `sched_write_latency_total_ms` | 写等待累计 |
| 144 | `sched_offline_events` | ONLINE→OFFLINE 次数 |
| 148 | `sched_probe_attempts` | 实际发出的探活 |
| 152 | `sched_probe_ok` | 探活成功 |
| 156 | `sched_probe_fail` | 探活失败 |
| 160 | `sched_restores` | OFFLINE→ONLINE 次数 |
| 164 | `sched_bad_crc` | 坏 CRC 拦截 |
| 168 | `sched_bad_unit` | 错站号拦截 |
| 172 | `sched_queue_drops` | 高优队列满丢弃 |

`sizeof(MbStats)==176`，由 Host `_Static_assert` 冻结。

---

## 3. 编译与实测记录

### 3.1 复现命令

```sh
# Host
gcc -std=c11 -Wall -Wextra -Werror -fsanitize=address,undefined \
  -I BSP/Inc BSP/Src/modbus.c BSP/Src/modbus_master.c BSP/Src/modbus_codec.c \
  BSP/Src/modbus_sched.c BSP/Src/modbus_router.c tests/host/test_modbus.c \
  -o build/host/test_modbus
./build/host/test_modbus

# Stage 5 从站
cmake -S . -B build/stage5_slave -G Ninja \
  -DCMAKE_TOOLCHAIN_FILE=cmake/gcc-arm-none-eabi.cmake \
  -DCMAKE_BUILD_TYPE=Debug -DBSP_MODBUS_SLAVE_UI=OFF -DBSP_MB_MULTI_SLAVE=ON
cmake --build build/stage5_slave

# Stage 5 主站
cmake -S . -B build/stage5_master -G Ninja \
  -DCMAKE_TOOLCHAIN_FILE=cmake/gcc-arm-none-eabi.cmake \
  -DCMAKE_BUILD_TYPE=Debug \
  -DBSP_MODBUS_MASTER_TEST=ON -DBSP_MB_SCHED_TEST=ON
cmake --build build/stage5_master
```

### 3.2 MB-E1 离线抗雪崩对比（115200，两个固定 10 s 窗口）

| 窗口 | 0x01 成功轮询 | 0x02 | 0x03 | 0x04 | 0x01 吞吐保持率 | 说明 |
|---|---:|---:|---:|---:|---:|---|
| 全在线基线 | **101** | 101 | 101 | 101 | 100% | 0x02 延迟 60 ms |
| 0x03 离线、关闭退避 | **41** | 41 | 0 | 41 | **40.5%** | 每轮 0x03 150 ms 超时 |
| 0x03 离线、开启退避 | **99** | 99 | 0 | 99 | **98.0%** | 0.5/1/2/4 s 探活 |

- 开启退避相对无退避提升 **99 − 41 = 58 次/10 s（+141%）**；相对全在线基线保持 **98.0% ≥ 85%** 目标。
- 0x03 恢复在线后 `recover_ok=1`，`recover_ms=3104`，落在 4 s 封顶探活周期内。
- 0x03 的 52 次超时在从站侧对应 `ignored_frames=52`，主站侧对应 `master_timeouts=52`，账目闭合。

### 3.3 高优写插队

| 指标 | 数值 |
|---|---:|
| 注入写请求数 | 21 |
| 周期内完成 | 20（第 21 个在阶段快照后完成） |
| 观察到插队（启动时轮询已到期） | 20 / 20 |
| 最近一次等待 | 44 ms |
| 最大等待 | 64 ms |
| 平均等待 | 32 ms（640 ms / 20） |

最大 64 ms 出现在 0x02 的 60 ms 延迟回复尚未结束时；高优写不能打断当前事务，但会在当前事务结束后优先于已到期的周期读发出，符合“当前事务结束后插队”的要求。

### 3.4 MB-E2 慢节点与畸形包

| 阶段（4 s） | 0x01 成功轮询 | 拦截/异常计数 | 结论 |
|---|---:|---|---|
| 0x04 坏 CRC | 46 | `sched_bad_crc=6` | 0x01 零污染 |
| 0x04 错站号（CRC 正确） | 45 | `sched_bad_unit=6` | 0x01 零污染 |
| 0x02 Busy（每 4 次一帧 0x06） | 45 | 异常 11 | 0x02 不误判离线 |

- `0x01` 全程 `node_fail=0`，最终 `queue_left=0`，无死锁、无队列泄漏。
- 从站原始帧 `raw_frames=2235` 与主站 `port_tx_frames=2235` 完全相等；广播帧在从站按 4 个节点展开，`frames_rx=2238`，账目可解释。

### 3.5 广播静默写

- 最终阶段发送 1 帧 `0x00 / FC06 / HR1=42`，主站 `master_broadcasts=1` 且零回复。
- 从站 `broadcast_writes=4`，SWD 读回 0x01–0x04 四个节点 `HR1` 低字均为 `0x002A`（42），证明 4 节点均执行且主站不等待回复。

### 3.6 Stage 4 回归

- 两板烧录当前默认单节点从站 + 当前 21 步主站脚本（`BSP_MB_STRESS_READS=200`）。
- 结果：`step=21 pass=21 fail=0 skip=0 fail_mask=0`；压测 `reads=200 errors=0 torn=0 crossings=1 done=1`。
- 说明 4 节点/调度器改动未回归 Stage 4 的寄存器分区、32 位快照和字节序路径。

---

## 4. 关键参数与资源

### 4.1 4 逻辑站号行为

| 站号 | 行为 | 默认/可配置 |
|---|---|---|
| `0x01` | 健康节点，快速响应，承载核心读写 | 默认；寄存器分区与 Stage 4 相同 |
| `0x02` | 慢速/重载：回复延迟或 Busy | `node2_delay_ms` 0/30/60（SWD 任意 ms）；`node2_busy_every` 0=关、4=每 4 次 |
| `0x03` | 易掉线：在线/完全静默 | `node3_online` 1/0；离线时忽略一切帧（含广播） |
| `0x04` | 故障：坏 CRC 或错站号 | `node4_bad_crc`、`node4_wrong_unit`、`node4_wrong_unit_id`（默认 1） |
| `0x00` | 广播静默写 | 所有在线节点执行，零回复 |

- 每节点独立 `MbDevice` 映射；默认 HR1 分别为 10/20/30/40，便于验证不串台。
- 命令寄存器 `0x00F0`：`0x0001/0x0002` 0x03 离线/在线，`0x0010/11/12` 0x02 延迟 0/30/60 ms，`0x0020/21` Busy 关/每 4 次，`0x0030/31/32/33` 0x04 正常/坏 CRC/错站号/两者，`0x00FF` 复位。

### 4.2 调度参数

| 参数 | 值 |
|---|---|
| 轮询周期 | 20 ms |
| 单事务超时 | 150 ms |
| 连续失败判离线阈值 | 3 |
| 退避阶梯 | 500 / 1000 / 2000 / 4000 ms（封顶） |
| 帧间隔（t3.5 保护） | 5 ms（115200 下规范 t3.5≈1.75 ms） |
| 高优写队列深度 | 8 |
| 单次写最多寄存器数 | 4 |
| 轮询表深度 | 8 |

### 4.3 资源

| 配置 | Flash | RAM | `g_mb_stats` | 说明 |
|---|---:|---:|---|---|
| Debug 默认从站 | 29,292 B = **44.70%** | 4,960 B = **24.22%** | `0x20000728`，176 B | 单节点，UI 开 |
| Release 默认从站 | 17,564 B = **26.80%** | 4,952 B = **24.18%** | `0x20000720`，176 B | 单节点，UI 开 |
| Stage 5 从站 | 27,708 B = **42.28%** | 5,144 B = **25.12%** | `0x2000058c`，176 B | 4 节点，UI 关 |
| Stage 5 主站 | 27,708 B = **42.28%** | 5,264 B = **25.70%** | `0x2000058c`，176 B | 调度实验 |
| Stage 4 回归从站 | 24,992 B = **38.13%** | 4,544 B = **22.19%** | `0x2000058c`，176 B | 单节点，UI 关 |
| Stage 4 回归主站 | 31,504 B = **48.07%** | 4,984 B = **24.34%** | `0x20000728`，176 B | 21 步 + 200 压测 |

全部配置 Flash ≤ 80%、RAM ≤ 80%；新增/修改文件 0 warning，仅 `oled_data.c` 2 条历史 warning。

### 4.4 SWD 关键地址（Stage 5 构建）

| 符号 | 地址 | 说明 |
|---|---|---|
| `g_mb_stats` | `0x2000058c` | 176 B，主/从共用布局 |
| `g_mb5_phase` | `0x20000968` | 0..10，10=DONE |
| `g_mb5_done` | `0x2000096c` | 1=实验结束 |
| `g_mb5_base_ok01` | `0x200009b8` | 全在线基线 0x01 成功数 |
| `g_mb5_noback_ok01` | `0x200009bc` | 无退避窗口 0x01 成功数 |
| `g_mb5_back_ok01` | `0x200009c0` | 开退避窗口 0x01 成功数 |
| `g_mb5_recover_ms` | `0x200009cc` | 0x03 恢复耗时 |
| `g_mb5_write_bypass` | `0x200009dc` | 写插队次数 |
| `g_mb5_write_lat_max_ms` | `0x200009e4` | 最大写等待 |
| `g_mb5_crc_rejects` / `unit_rejects` | `0x200009ec` / `0x200009f0` | 坏 CRC / 错站号拦截 |
| `g_mb5_queue_left` | `0x20000a50` | 结束队列残留 |
| `g_mbrtr_cfg` | `0x20000dc8` | 4 节点行为配置（24 B） |
| `g_mbrtr_cmd_frames` | `0x20000de0` | 命令帧计数 |
| `g_mbrtr_raw_unit0` | `0x20000de8` | 原始广播帧计数 |

---

## 5. 证据文件

| 文件 | 内容 |
|---|---|
| `raw/host_build.log` / `raw/host_run.log` | Host 严格编译与运行 |
| `raw/build_release.log` / `raw/build_slave_115200.log` / `raw/build_master_115200.log` | 全量与 Stage 5 构建 |
| `raw/build_regress_slave.log` / `raw/build_regress_master.log` | Stage 4 回归构建 |
| `raw/symbols.txt` | 各 profile 的 `g_mb_stats`、`g_mb5_*`、`g_mbrtr_*` 地址 |
| `raw/env_probe.log` | 工具链、双 ST-Link USB 位置、串口节点 |
| `raw/flash_slave_115200.log` / `raw/flash_master_115200.log` | Stage 5 双板烧录与 Verify |
| `raw/swd_master_115200.log` / `raw/swd_slave_115200.log` | MB-E1/E2、写插队、广播、统计原始 SWD 转储 |
| `raw/swd_regress_master.log` / `raw/swd_regress_slave.log` | Stage 4 21/21 + 200 次压测回归 |
| `raw/restore_132.log` / `raw/restore_133.log` | 测后全片恢复与 Verify |
| `mb_e1_compare.csv` / `phase_results.csv` / `summary_115200.csv` / `resources.csv` | 量化汇总 |

---

## 6. 已知限制与下一步（仅代码侧）

1. Stage 5 只在 115200 8E1 双板桌面短接线环境实测；9600 及其它波特率、长线、终端偏置、EMI 未测。
2. 0x02 的延迟/Busy 与 0x04 的坏 CRC/错站号是确定性注入（固定延迟/每 N 次/开关），不是概率型随机故障模型；更接近现场的概率分布与突发错误未建模。
3. 高优写队列深度 8、单次最多 4 寄存器；超出即丢弃并计 `sched_queue_drops`，没有重试/落盘队列。
4. 调度器健康状态只保存在 RAM，复位后所有节点重新按 ONLINE 开始；没有持久化离线历史。
5. 0x02 的 60 ms 延迟会占住半双工总线，因此高优写最大等待仍受当前事务约束（本轮 64 ms）；若要进一步压低，需要主站层可中断事务或从站快速 Busy 预答复。
6. Host 调度测试是单线程确定性假总线 + 手工推进 `now_ms`，没有抢占式多线程撕裂压力；MCU 侧由状态机与 5 ms 帧间隔保证。
7. Stage 5 主站实验依赖从站先启动：本轮按“先烧从站、后烧主站”的顺序得到 20/20 命令确认；若主站先启动并跨过从站复位窗口，早期配置命令可能丢失（已实测到一次），后续可加入命令重试/握手。
8. 0x00 广播命令路径保留但主站实验使用单播确认路径；广播命令的零回复时序未作为独立阶段重复测试。
