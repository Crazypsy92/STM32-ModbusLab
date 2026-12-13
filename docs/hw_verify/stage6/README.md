# Stage 6 / V1.0：FC08 诊断、RTT 直方图、安全改参防变砖与 IWDG 自救

- 记录时间：2026-12-13 15:05–16:10（Asia/Shanghai）
- 工程：`/home/mythepsy92/program/Cube_MX/Cmake/STM32F103C8T6/Agreement/ModbusLab`
- 总线：双板 USART2 `PA2=TX` / `PA3=RX` → 自动流向 TTL↔RS485 模块，`1-3.2` 从站、`1-3.3` 主站，115200 8E1
- 结论：`HOST PASS` / `BUILD PASS` / `BUS PASS`（115200 主档 + 9600 改参确认/复位持久化）；单元站号改参、KEY1 恢复出厂上电路径本轮 `NOT TESTED`

---

## 1. 结果分栏

| 项目 | 状态 | 证据 |
|---|---|---|
| Host 单测（GCC `-Werror` + ASan/UBSan） | **HOST PASS**，0 error / 0 warning | `raw/host_build.log`、`raw/host_run.log` |
| Debug / Release 构建 | **BUILD PASS**，0 error；自有代码 0 warning | `raw/build_debug_slave.log`、`raw/build_debug_master.log`、`raw/build_release.log` |
| Stage 4/5 回归构建 | **BUILD PASS** | `raw/build_regress_slave.log`、`raw/build_regress_master.log`、`raw/build_s5_slave.log`、`raw/build_s5_master.log` |
| **MB-HL2** FC08 诊断一致性 | **BUS PASS**：注入 5 CRC 错、3 广播写、2 异常；帧增量 11、请求增量 6、CRC 增量 5、异常增量 2、无回复增量 3、广播写增量 3，全部等于预期；最终 FC08 快照的 `frames_rx/requests` 与 SWD `g_mb_stats` 的 `frames_rx/requests/responses` 均为 **25734**，CRC/异常/无回复均为 0，100% 一致 | `raw/swd_master_p6.log`、`raw/swd_slave_p6.log`、`fc08_consistency.csv` |
| **MB-E3** 改波特率不确认→回滚 | **BUS PASS**：115200→9600 请求后 7 s 试用窗内不确认，**7146 ms** 自动回滚，主站 115200 恢复通联（窗口内 42 次超时） | `raw/swd_master_p6.log`、`e3_timeline.csv` |
| **MB-E3** 改波特率后确认→生效 | **BUS PASS**：9600 下提交确认后 10/10 次轮询成功，状态寄存器 `state=COMMITTED`、`baud=9600` | 同上 |
| **MB-E3** 掉电/复位保持 | **BUS PASS**：在 9600 下触发 IWDG 复位，从站重启后 `cfg_loaded=1` 且直接以 9600 应答，证明末页配置在复位后生效 | 同上 |
| **MB-E3** 恢复 115200 / 恢复出厂命令 | **BUS PASS**：9600→115200 确认恢复 10/10；`FACTORY` 命令 + 确认后回到 115200/unit1 并落盘 | 同上 |
| **MB-HL4** IWDG 自救 | **BUS PASS**：FC06 `CMD=0x00DD` 注入主循环卡死，主站 11 次超时后从站复位并自动重连；**1994 ms** 恢复首帧；`RCC->CSR` 锁存 `0x24000000`，标志 `0x09`（IWDG+PIN），`rst_iwdg=1` | `raw/swd_master_p6.log`、`raw/swd_slave_p6.log`、`iwdg_recovery.csv` |
| **MB-HL1** 稳态与 RTT | **BUS PASS**：180004 ms 连续运行，**25715 帧**，142.85 fps；超时 0、CRC 0、串口错误 0、t1.5 违规 0；RTT min/p50/p99/max = 4686/4800/4800/4719 µs（p50/p99 为 100 µs 桶上沿） | `steady_rtt.csv`、`raw/swd_master_p6.log` |
| Stage 4 总线回归（当前代码） | **BUS PASS**：21/21，fail=0、skip=0、fail_mask=0；200 次 HR6/HR7 压测 errors=0、torn=0、crossings=1 | `raw/swd_regress_master.log`、`raw/swd_regress_slave.log` |
| Stage 5 双板复跑 | **NOT TESTED**（本轮仅构建 + Host 调度器单测） | `raw/build_s5_*.log` |
| 站号远程修改（总线） | **NOT TESTED**（状态机由 Host 单测覆盖） | `tests/host/test_modbus.c` |
| KEY1 上电恢复出厂 | **NOT TESTED**（命令恢复出厂已在总线验证） | — |
| 测后恢复 | 两块板回写测试前 128 KiB 全片备份，`Verified OK` | `raw/restore_132.log`、`raw/restore_133.log` |

> `HOST PASS` 只代表纯 C 协议/状态机；`BUS PASS` 只代表本次 115200/9600 桌面短接线双板环境。本轮没有把 Host/回环结果当作总线结果。

---

## 2. 核心代码变更与接口

### 2.1 文件清单

| 文件 | 变更 |
|---|---|
| `BSP/Inc/modbus.h`、`BSP/Src/modbus.c` | FC08 子功能 0x0000/0x000A~0x000F + 32 位实验室快照 0x00F0；新增安全改参区 HR0x18~0x1F；`no_response`/`diag_clears` 等计数；`MbStats` 尾部追加 22 个字段（176~260，`sizeof=264`） |
| `BSP/Inc/modbus_rtt.h`、`BSP/Src/modbus_rtt.c` | 新增纯 C 80 桶微秒直方图：`samples/min/max/total/p50/p99/overflow/hist[80]`，`uint32_t` 计数防饱和 |
| `BSP/Inc/modbus_param.h`、`BSP/Src/modbus_param.c` | 新增纯 C 改参守护状态机：IDLE→PENDING→TRIAL→COMMITTED，5~10 s（默认 7000 ms）试用窗、确认、超时回滚、应用/落盘失败计数、恢复出厂请求 |
| `BSP/Inc/modbus_cfg.h`、`BSP/Src/modbus_cfg.c` | 新增末页 Flash 配置镜像（0x0800FC00，magic `MBC6`、CRC16、unit、baud）；擦写只在主循环、确认回帧发送完成且 UART 空闲后执行 |
| `BSP/Inc/modbus_wdg.h`、`BSP/Src/modbus_wdg.c` | 新增 IWDG 1.4 s（LSI 40 kHz，PR=64，RLR=874）、`DBGMCU_CR_DBG_IWDG_STOP`、上电先锁存 `RCC->CSR` 再 `RMVF`、BKP_DR1 跨复位 IWDG 计数 |
| `BSP/Src/modbus_master.c` | 可选 `now_us` 传输回调；每个单播正常/异常回复采样 RTT；新增 `MbMaster_Diagnostics()`、`MbMaster_Pdu()/PduLen()` |
| `BSP/Src/modbus_port.c` | 新增 `MbPort_NowUs()`（DWT 周期差分累加为单调微秒，处理 59.65 s 回绕）、`MbPort_RxIdle()` |
| `BSP/Src/modbus_device.c` | 从站接入改参守护、Flash 持久化、上电加载/KEY1 恢复出厂、IWDG 喂狗、RAM/命令卡死注入；状态镜像到 HR0x1C~0x1F |
| `BSP/Inc/modbus_stage6.h`、`BSP/Src/modbus_stage6.c` | 新增 Stage 6 主站实验：FC08 一致性 → 改参回滚/确认/持久化 → IWDG 卡死恢复 → 180 s 稳态 RTT |
| `Core/Src/main.c` | 上电早期 `MbWdg_LatchResetCause()`；Modbus 构建统一启动 1.4 s IWDG 并在主循环喂狗；P6 构建入口 |
| `CMakeLists.txt` | 新增 `BSP_MB_P6_TEST`、`BSP_MB_IWDG_ENABLE` 选项与新源文件 |
| `tests/host/test_modbus.c`、`tests/host/README.md` | FC08/RTT/改参状态机单测；`g_mb_stats` 偏移断言扩展到 264 B |

### 2.2 FC08 接口与语义

```c
int MbMaster_Diagnostics(MbMaster *m, uint8_t unit, uint16_t sub,
                         const uint8_t *data, uint16_t data_len);
const uint8_t *MbMaster_Pdu(const MbMaster *m);   /* rsp+2，FC08 无 byte-count */
uint16_t MbMaster_PduLen(const MbMaster *m);      /* rsp_len-4 */
```

| 子功能 | 行为 |
|---|---|
| `0x0000` Return Query Data | 原样回显 sub-function + 查询数据；Host 与总线均验证 |
| `0x000A` Clear Counters | 清零 `frames_rx/crc_errors/frame_errors/ignored_frames/broadcast_writes/exception_replies/requests/no_response/errors`；保留 `responses` 与 `diag_clears` |
| `0x000B` Bus Message Count | 返回 `frames_rx & 0xFFFF` |
| `0x000C` Bus Communication Error Count | 返回 `crc_errors & 0xFFFF` |
| `0x000D` Bus Exception Error Count | 返回 `exception_replies & 0xFFFF` |
| `0x000E` Server Message Count | 返回 `requests & 0xFFFF` |
| `0x000F` Server No Response Count | 返回广播/静默无回复数 `no_response & 0xFFFF` |
| `0x00F0` Lab Snapshot（厂商扩展） | 单帧返回 7 个 32 位计数：`frames_rx, crc_errors, exception_replies, requests, no_response, ignored_frames, broadcast_writes`，用于与 SWD 原子对账 |

未知子功能返回异常 01；广播 FC08 保持静默。标准子功能按规范返回 16 位，超过 65535 会截断；32 位核对使用 0x00F0。

### 2.3 安全改参接口与寄存器

```c
void MbParam_Init(MbParam*, uint8_t unit, uint32_t baud, uint32_t trial_ms,
                  int (*apply)(void*, uint8_t, uint32_t),
                  int (*persist)(void*, uint8_t, uint32_t), void *ctx);
int  MbParam_Request(MbParam*, uint8_t unit, uint32_t baud);
int  MbParam_Factory(MbParam*, uint8_t default_unit, uint32_t default_baud);
int  MbParam_ApplyPending(MbParam*, uint32_t now_ms);
int  MbParam_Confirm(MbParam*, uint32_t now_ms);
void MbParam_Tick(MbParam*, uint32_t now_ms);
```

| HR | 名称 | 说明 |
|---|---|---|
| 0x18 | `CFG_BAUD` | RW，值为 `baud/100`（9600→96，115200→1152），白名单 1200..115200 |
| 0x19 | `CFG_UNIT` | RW，1..247 |
| 0x1A | `CFG_COMMIT` | WO，写 `0xA5C3` 且在 TRIAL 态才确认 |
| 0x1B | `CFG_FACTORY` | WO，写 `0x5AFE` 进入默认参数试用路径 |
| 0x1C | `STATUS_CFG_STATE` | RO 0=IDLE 1=TRIAL 2=COMMITTED |
| 0x1D | `STATUS_CFG_ROLLBACKS` | RO 回滚次数 |
| 0x1E | `STATUS_CFG_COMMITS` | RO 确认次数 |
| 0x1F | `STATUS_RST_CAUSE` | RO 上电锁存的 `RCC->CSR` 映射（IWDG=0x08、PIN=0x01、POR=0x02、SW=0x04） |

流程：FC06 写入目标 → 从站先回 FC06 确认帧 → TX 完成且 UART 空闲后应用新参数并开 7000 ms 试用窗 → 新参数下收到 `CFG_COMMIT` 则锁定并把 `{unit,baud}` 写入末页 → 超时则恢复旧参数。Flash 擦写不在中断中，且在确认回帧发送完成后执行。

### 2.4 IWDG / RTT 接口

```c
void     MbWdg_LatchResetCause(void);   /* 上电最早期，读 CSR 后再 RMVF */
void     MbWdg_PublishResetStats(void);
uint32_t MbWdg_Start(uint32_t nominal_ms);  /* 返回实际超时，实测 1400 */
void     MbWdg_Feed(void);                  /* 仅主循环调用 */
void     MbWdg_FreezeOnHalt(void);          /* DBGMCU IWDG_STOP */

void     MbRtt_Reset(MbRttStats*);
void     MbRtt_Add(MbRttStats*, uint32_t rtt_us);
uint32_t MbRtt_BinOf(uint32_t rtt_us);
uint32_t MbRtt_BinUpperUs(uint32_t bin);
```

RTT 从“请求 TX 完成”量到“完整回复帧被 t3.5 关闭”；80 桶宽度为 100 µs（0–6.4 ms）/1 ms（6.4–14.4 ms）/8 ms（14.4–78.4 ms），p50/p99 取桶上沿。

### 2.5 `g_mb_stats` 追加字段

历史 176 B 与所有 Stage 4/5 偏移不变，新增：

| 偏移 | 字段 | 偏移 | 字段 |
|---:|---|---:|---|
| 176 | `diag_clears` | 220 | `rtt_p50_us` |
| 180 | `no_response` | 224 | `rtt_p99_us` |
| 184 | `cfg_requests` | 228 | `rtt_hist_overflow` |
| 188 | `cfg_commits` | 232 | `rst_iwdg` |
| 192 | `cfg_rollbacks` | 236 | `rst_por` |
| 196 | `cfg_timeouts` | 240 | `rst_pin` |
| 200 | `cfg_persist_errors` | 244 | `rst_sw` |
| 204 | `cfg_loaded` | 248 | `rst_csr` |
| 208 | `rtt_samples` | 252 | `rst_iwdg_total` |
| 212 | `rtt_min_us` | 256 | `hang_injections` |
| 216 | `rtt_max_us` | 260 | `wdg_nominal_ms` |

`sizeof(MbStats)==264`，由 Host `_Static_assert` 冻结；Debug Stage 6 的地址为 `0x2000058C`（Release `0x20000584`）。

---

## 3. 编译与实测记录

### 3.1 复现命令

```sh
# Host
gcc -std=c11 -Wall -Wextra -Werror -fsanitize=address,undefined \
  -I BSP/Inc BSP/Src/modbus.c BSP/Src/modbus_master.c BSP/Src/modbus_codec.c \
  BSP/Src/modbus_sched.c BSP/Src/modbus_router.c BSP/Src/modbus_rtt.c \
  BSP/Src/modbus_param.c tests/host/test_modbus.c -o build/host6/test_modbus
./build/host6/test_modbus

# Stage 6 从站（单节点、无 UI、IWDG）
cmake -S . -B build/p6_slave -G Ninja \
  -DCMAKE_TOOLCHAIN_FILE=cmake/gcc-arm-none-eabi.cmake \
  -DCMAKE_BUILD_TYPE=Debug -DBSP_MODBUS_SLAVE_UI=OFF -DBSP_MB_IWDG_ENABLE=ON
cmake --build build/p6_slave

# Stage 6 主站
cmake -S . -B build/p6_master -G Ninja \
  -DCMAKE_TOOLCHAIN_FILE=cmake/gcc-arm-none-eabi.cmake \
  -DCMAKE_BUILD_TYPE=Debug -DBSP_MODBUS_MASTER_TEST=ON -DBSP_MB_P6_TEST=ON
cmake --build build/p6_master

# Release 从站
cmake -S . -B build/p6_release -G Ninja \
  -DCMAKE_TOOLCHAIN_FILE=cmake/gcc-arm-none-eabi.cmake \
  -DCMAKE_BUILD_TYPE=Release -DBSP_MODBUS_SLAVE_UI=OFF
cmake --build build/p6_release
```

烧录/读取（`tools/hw/stage6_dump.py` 用 `nm -S` 解析符号，OpenOCD 只读内存）：

```sh
openocd -f interface/stlink.cfg -f target/stm32f1x.cfg \
  -c "adapter usb location 1-3.3" \
  -c "program build/p6_master/STM32-ModbusLab.elf verify reset exit"

python3 tools/hw/stage6_dump.py --location 1-3.3 \
  --elf build/p6_master/STM32-ModbusLab.elf --resume \
  --symbol g_mb_stats --symbol g_mb6_phase --symbol g_mb6_final_snapshot
```

### 3.2 MB-HL2 FC08 注入与对账

| 检查 | 注入 | 预期增量 | 实测增量 | 结果 |
|---|---:|---:|---:|---|
| `frames_rx` | 5 CRC + 3 广播 + 2 异常 + 1 快照 | 11 | 11 | PASS |
| `crc_errors` | 5 | 5 | 5 | PASS |
| `exception_replies` | 2 | 2 | 2 | PASS |
| `requests` | 3 广播 + 2 异常 + 1 快照 | 6 | 6 | PASS |
| `no_response` | 3 广播 | 3 | 3 | PASS |
| `broadcast_writes` | 3 | 3 | 3 | PASS |
| 16 位标准子功能 vs 快照 | — | 一致 | `g_mb6_fc08_std_ok=1` | PASS |
| 最终快照 vs SWD | — | 25734/25734 | 25734/25734 | PASS |

最终快照 7 字：`25734, 0, 0, 25734, 0, 0, 0`；SWD `g_mb_stats` 前 8 字：`requests=responses=frames_rx=25734`、`errors/crc_errors/frame_errors/ignored_frames=0`，逐项一致。

### 3.3 MB-E3 安全改参

| 场景 | 过程 | 结果 |
|---|---|---|
| 不确认回滚 | 115200 下发 9600，保持在 115200 轮询 | 试用窗 **7146 ms** 后从站回到 115200；窗口内 42 次超时；`state=IDLE`、`rollbacks>=1` |
| 新参数确认 | 9600 下写 `CFG_COMMIT=0xA5C3` | 10/10 轮询成功；`state=COMMITTED`、`baud=9600` |
| 复位持久化 | 9600 下注入 IWDG 卡死 | 复位后 `cfg_loaded=1`，从站仍以 9600 应答 |
| 恢复 115200 | 9600 下发 115200，切主站后确认 | 10/10 成功；`baud=115200` |
| 恢复出厂 | 115200 下发 `0x5AFE` 后确认 | `state=COMMITTED`、`unit=1`、`baud=115200`，Flash 记录为默认值 |

### 3.4 MB-HL4 IWDG

| 项目 | 数值 |
|---|---:|
| 卡死注入 | FC06 `HR0x0F = 0x00DD` |
| IWDG 标称 | 1400 ms（LSI 40 kHz，PR=64，RLR=874） |
| 主站观察超时 | 11 次 |
| 复位+启动到首帧回复 | **1994 ms** |
| 复位标志 | `RCC->CSR=0x24000000`，映射 `0x09`（IWDG + PIN） |
| 从站统计 | `rst_iwdg=1`；`rst_iwdg_total=3`（BKP_DR1 跨多次台架复位累计，不是单轮值） |
| 自动恢复 | 主站调度器超时后继续轮询，从站复位完成即恢复；无人工复位 |

### 3.5 MB-HL1 稳态与 RTT

| 项目 | 数值 |
|---|---:|
| 时长 | 180004 ms |
| 成功帧 | **25715** |
| 帧率 | **142.85 fps** |
| 超时 / CRC / 串口错误 / t1.5 违规 | 0 / 0 / 0 / 0 |
| RTT 样本 | 25715 |
| min | 4686 µs |
| p50（桶上沿） | 4800 µs |
| p99（桶上沿） | 4800 µs |
| max | 4719 µs |
| 直方图溢出 | 0 |

p50/p99 是 100 µs 桶的上沿，故显示 4800 µs 而精确 max 为 4719 µs；原始 RTT 均落在 4.70–4.80 ms 桶内。master 侧 `master_requests=25933`、`master_ok=25870`、`master_timeouts=53`（42 次来自回滚窗口、11 次来自 IWDG 卡死，稳态 0 次）。

### 3.6 Stage 4 回归

- 从站：默认单节点，`BSP_MODBUS_SLAVE_UI=OFF`
- 主站：`BSP_MODBUS_MASTER_TEST=ON`、`BSP_MB_STRESS_READS=200`
- 结果：`step=21 pass=21 fail=0 skip=0 fail_mask=0 done=1`；压测 `reads=200 errors=0 torn=0 crossings=1 done=1`
- 证明 Stage 6 的寄存器区/统计尾部/守护代码未回归 Stage 4 的 21 步、异常、广播、32 位快照与字节序路径。

---

## 4. 关键参数与资源

### 4.1 参数

| 参数 | 值 |
|---|---|
| FC08 支持子功能 | 0x0000、0x000A、0x000B、0x000C、0x000D、0x000E、0x000F（+0x00F0 厂商快照） |
| 改参试用窗 | 7000 ms（可配 5000–10000 ms） |
| 改参应用时机 | FC06 确认帧 TX 完成且 UART 空闲后 |
| Flash 配置页 | `0x0800FC00`（末页 1 KiB），magic `MBC6`，CRC16 |
| IWDG 标称 | 1400 ms；实测恢复 1994 ms（含复位启动） |
| RTT 直方图 | 80 桶，100 µs / 1 ms / 8 ms 三段 |
| 稳态帧率 | 142.85 fps @115200 8E1 |

### 4.2 资源（V1.0）

| 构建 | Flash | RAM | `g_mb_stats` |
|---|---:|---:|---|
| Debug V1.0 默认从站（UI 开） | 34668 B / **52.90%** | 5544 B / **27.07%** | `0x20000728` |
| Release V1.0 默认从站（UI 开） | 20348 B / **31.05%** | 5536 B / **27.03%** | `0x20000720` |
| Debug Stage 6 从站 | 30388 B / **46.37%** | 5128 B / **25.04%** | `0x2000058C` |
| Debug Stage 6 主站 | 32076 B / **48.94%** | 5664 B / **27.66%** | `0x2000058C` |
| Release Stage 6 从站 | 16308 B / **24.88%** | 5120 B / **25.00%** | `0x20000584` |
| Stage 4 回归从站 | 30388 B / 46.37% | 5128 B / 25.04% | `0x2000058C` |
| Stage 4 回归主站 | 33692 B / 51.41% | 5448 B / 26.60% | `0x20000728` |
| Stage 5 4 节点从站 | 30040 B / 45.84% | 5808 B / 28.36% | `0x2000058C` |
| Stage 5 调度主站 | 29920 B / 45.65% | 5728 B / 27.97% | `0x2000058C` |

全部构建满足 Flash ≤ 80%、RAM ≤ 80%。完整表见 `resources.csv`。

---

## 5. 已知限制与下一步待办（仅代码侧）

1. **站号改参只做了 Host 状态机验证**：总线脚本只切换 9600↔115200；unit id 改参路径相同，但需要主站脚本同步改地址后再做一轮双板实测。
2. **p50/p99 为直方图桶上沿**：100 µs 分辨率足以覆盖 115200 稳态，但不是精确次序统计量；如需更细可增加桶数或 P² 分位数。
3. **试用窗内的重复改参请求**：守护状态机会拒绝（`rejects` 递增），但 FC06 回显仍为成功；主站应以 `STATUS_CFG_STATE` 为准。下一步可在派发前直接返回异常 06。
4. **Flash 提交窗口**：末页擦除/编程期间 CPU 停顿，落在该窗口的帧可能丢失；本轮稳态未出现丢帧，但提交时序仍未做队列化。
5. **标准 FC08 计数为 16 位**：超过 65535 截断，这是规范行为；需要长跑绝对计数时使用 0x00F0 的 32 位快照。
6. **KEY1 上电恢复出厂未做总线实测**：命令 `CFG_FACTORY` 路径已验证；按键上电路径需要人工按住 KEY1 复位。
7. **Stage 5 双板场景本轮未复跑**：Stage 5 构建与 Host 调度器单测通过，双板总线只复跑了 Stage 4 回归。
8. **测试后恢复**：两板已回写测试前 128 KiB 备份并 `Verified OK`；`raw/` 下的日志为原始 OpenOCD 输出，未人工改数。
