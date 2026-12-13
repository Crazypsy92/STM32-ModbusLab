# 裸机 Modbus RTU：协议核、主从引擎、诊断与安全改参

## 范围和来源

复用 VirtualEmbeddedLab 的[寄存器映射](https://github.com/Crazypsy92/VirtualEmbeddedLab/blob/3faa91ea59f4dbb4b44205aa730bc2eb7d14771d/docs/stage8_2_register_map.md)与上位机协议契约。本项目按 RTU 规范独立实现限定功能码的轻量 C 协议核，不移植 Zephyr/FreeModbus。参考 [Modbus Serial Line V1.02](https://www.modbus.org/file/secure/modbusoverserial.pdf)。

| 模块 | 职责 |
|---|---|
| `BSP/Inc/modbus.h`、`BSP/Src/modbus.c` | 纯 C：CRC-16/MODBUS、ADU 解析/封装、异常帧、从站映射、FC01~FC06/FC08/FC0F/FC10；不含 `stm32...` 头文件 |
| `BSP/Src/modbus_master.c` | 纯 C：非阻塞主站请求状态机、FC08 主站辅助、RTT 采样入口 |
| `BSP/Src/modbus_sched.c`、`modbus_router.c` | 纯 C：多节点非阻塞调度器、4 逻辑从站路由器 |
| `BSP/Src/modbus_rtt.c` | 纯 C：80 桶微秒 RTT 直方图与 p50/p99 |
| `BSP/Src/modbus_param.c` | 纯 C：改参预提交/试用窗/确认/回滚状态机 |
| `BSP/Src/modbus_port.c` | USART2 `PA2/PA3` + TIM3 寄存器级移植层：t1.5/t3.5、异步 TX、DWT 微秒时钟、错误统计 |
| `BSP/Src/modbus_cfg.c` | 末页 Flash 配置记录（magic + CRC16），仅主循环擦写 |
| `BSP/Src/modbus_wdg.c` | IWDG 1.4 s、复位原因锁存、DBGMCU halt 冻结 |
| `BSP/Src/modbus_device.c` | 从站应用：寄存器/线圈映射、安全改参、Flash 持久化、IWDG 喂狗、卡死注入 |
| `BSP/Src/modbus_stage6.c` | Stage 6 主站实验：FC08 对账、E3 改参、IWDG、180 s 稳态 RTT |

## 协议核接口（Host 可测）

```c
uint16_t Mb_Crc16(const uint8_t *data, size_t size);
size_t   Mb_AduFinish(uint8_t *adu, size_t unit_pdu_len);   /* 追加小端 CRC */
MbAduStatus Mb_AduParse(const uint8_t *adu, size_t len, MbAdu *out);
size_t   Mb_AduException(uint8_t *adu, uint8_t unit, uint8_t fc, uint8_t ex);

void     Mb_Init(MbDevice *dev);
void     Mb_SetUnit(MbDevice *dev, uint8_t unit);
void     Mb_SetFault(MbDevice *dev, uint8_t fault);         /* 注入异常 04 */
size_t   Mb_Process(MbDevice *dev, const uint8_t *rx, size_t len,
                    uint8_t tx[MB_RTU_MAX_ADU]);

void     MbMaster_Init(MbMaster *m);
int      MbMaster_Read(...);            /* FC01/02/03/04 */
int      MbMaster_WriteCoil(...);       /* FC05 */
int      MbMaster_WriteRegister(...);   /* FC06 */
int      MbMaster_WriteCoils(...);      /* FC0F */
int      MbMaster_WriteRegisters(...);  /* FC10 */
int      MbMaster_Diagnostics(...);     /* FC08 子功能/回显/诊断 */
int      MbMaster_StartRaw(...);        /* 故意坏 CRC/非法帧测试 */
int      MbMaster_Poll(MbMaster *m, const MbTransport *tr, void *ctx);
```

- ADU 长度硬限制 `4..256` 字节；CRC 低字节先发。
- 从站支持 FC01/02/03/04/05/06/08/0F/10，异常 01/02/03/04/05/06。
- 站号 `0x00` 广播只执行合法写，严格零回复；广播读/广播 FC08 静默。
- CRC 错、其他站号、截断/越界帧静默；多写先整体校验再提交。
- 主站 `MbMaster_Poll()` 不等待应答；发送完成后仅检查一次接收队列，超时由 `now_ms` 回调推进。

## FC08 诊断

| 子功能 | 含义 | 数据 |
|---|---|---|
| `0x0000` | Return Query Data | 原样回显查询数据 |
| `0x000A` | Clear Counters | 清零 FC08 可见诊断计数 |
| `0x000B` | Bus Message Count | `frames_rx & 0xFFFF` |
| `0x000C` | Bus Communication Error Count | `crc_errors & 0xFFFF` |
| `0x000D` | Bus Exception Error Count | `exception_replies & 0xFFFF` |
| `0x000E` | Server Message Count | `requests & 0xFFFF` |
| `0x000F` | Server No Response Count | `no_response & 0xFFFF` |
| `0x00F0` | Lab Snapshot（厂商扩展） | 7×32 位：frames、crc、exception、requests、no_response、ignored、broadcast |

标准计数按规范返回 16 位；长跑绝对计数用 0x00F0。未知子功能返回异常 01。

## 安全改参（HR0x18~0x1F）

| HR | 名称 | 说明 |
|---|---|---|
| 0x18 | `CFG_BAUD` | RW，`baud/100`（9600→96，115200→1152） |
| 0x19 | `CFG_UNIT` | RW 1..247 |
| 0x1A | `CFG_COMMIT` | WO `0xA5C3`，TRIAL 态确认 |
| 0x1B | `CFG_FACTORY` | WO `0x5AFE` |
| 0x1C | `STATUS_CFG_STATE` | RO 0=IDLE 1=TRIAL 2=COMMITTED |
| 0x1D | `STATUS_CFG_ROLLBACKS` | RO |
| 0x1E | `STATUS_CFG_COMMITS` | RO |
| 0x1F | `STATUS_RST_CAUSE` | RO IWDG=0x08、PIN=0x01、POR=0x02、SW=0x04 |

FC06 写目标后从站先回显，TX 完成且 UART 空闲后应用新参数并启动 7000 ms 试用窗；新参数下收到提交魔数则锁定并写 Flash 末页，超时则恢复旧参数。Flash 擦写不在中断中。KEY1 上电按住可清配置回默认。

## RTT 直方图

主站每个单播正常/异常回复采样一次：从请求 TX 完成到完整回复帧被 t3.5 关闭。80 桶：0–6.4 ms 每桶 100 µs，6.4–14.4 ms 每桶 1 ms，14.4–78.4 ms 每桶 8 ms。p50/p99 取桶上沿，min/max 为精确值。`MbPort_NowUs()` 用 DWT 周期差累加，避免 59.65 s 计数器回绕产生异常大样本。

## 统计 `g_mb_stats`

字段顺序冻结，旧字段 `requests/responses/errors` 保持在前，新字段全部追加。V1.0 大小 **264 B**：

| 区域 | 字段 |
|---|---|
| 0..84 | 历史 Stage 3/4 字段：`requests`、`responses`、`errors`、`frames_rx`、`crc_errors`、`frame_errors`、`ignored_frames`、`broadcast_writes`、`exception_replies`、`uart_errors`、`rx_overflows`、`slave_tx_drops`、`master_*`、`port_tx_frames`、`t15_violations` |
| 88..108 | Stage 4：`snapshot_reads`、`counter_reads`、`torn_reads`、`counter_crossings`、`codec_roundtrips`、`codec_errors` |
| 112..172 | Stage 5：`sched_*` 16 个字段 |
| 176..180 | `diag_clears`、`no_response` |
| 184..204 | `cfg_requests/commits/rollbacks/timeouts/persist_errors/loaded` |
| 208..228 | `rtt_samples/min/max/p50/p99/hist_overflow` |
| 232..252 | `rst_iwdg/por/pin/sw`、`rst_csr`、`rst_iwdg_total` |
| 256..260 | `hang_injections`、`wdg_nominal_ms` |

Debug Stage 6 地址 `0x2000058C`，Release `0x20000584`；尾部偏移由 Host `_Static_assert` 冻结。完整偏移见 `docs/hw_verify/stage6/README.md` §2.5。

## 接线与配置

| STM32F103C8T6 | 自动流向 RS485 模块 | 对端 |
|---|---|---|
| PA2 / USART2_TX | DI（TTL 输入） | — |
| PA3 / USART2_RX | RO（TTL 输出） | — |
| 3.3 V / GND | VCC / GND（按模块宽压规格） | — |
| — | A+ / B- | 对端 A+ / B-，两板共地 |

- 模块为宽压自动流向型，无手动 DE//RE；MCU 不驱动 `PA8`，不使用 USART1 `PA9/PA10`。
- 默认 115200 8E1、从站地址 1。RXNE 时间戳 + TIM3 1 MHz 关帧：>19200 采用 750/1750 µs 加 1 字符保护（115200 时 t1.5≈846 µs、t3.5≈1846 µs）；低波特率按 1.5/3.5 字符时间计算。`USART2->BRR=0x0139`（36 MHz / 115200）。
- `PA3` 输入上拉，模块未上电/未接线时保持确定空闲高电平。

## 构建与测试模式

```sh
# 默认从站
cmake --preset Debug && cmake --build --preset Debug

# Stage 6 从站（单节点、无 UI、IWDG）
cmake -S . -B build/p6_slave -G Ninja \
  -DCMAKE_TOOLCHAIN_FILE=cmake/gcc-arm-none-eabi.cmake \
  -DCMAKE_BUILD_TYPE=Debug -DBSP_MODBUS_SLAVE_UI=OFF -DBSP_MB_IWDG_ENABLE=ON
cmake --build build/p6_slave

# Stage 6 主站实验
cmake -S . -B build/p6_master -G Ninja \
  -DCMAKE_TOOLCHAIN_FILE=cmake/gcc-arm-none-eabi.cmake \
  -DCMAKE_BUILD_TYPE=Debug -DBSP_MODBUS_MASTER_TEST=ON -DBSP_MB_P6_TEST=ON
cmake --build build/p6_master

# 单板软件回环
cmake -S . -B build/loop -G Ninja \
  -DCMAKE_TOOLCHAIN_FILE=cmake/gcc-arm-none-eabi.cmake \
  -DCMAKE_BUILD_TYPE=Debug -DBSP_MODBUS_MASTER_TEST=ON -DBSP_MODBUS_LOOPBACK=ON
cmake --build build/loop
```

可选：`-DBSP_MODBUS_BAUD=9600`、`-DBSP_MODBUS_UNIT_ID=2`、`-DBSP_MB_MULTI_SLAVE=ON`、`-DBSP_MB_SCHED_TEST=ON`、`-DBSP_MB_P6_TEST=ON`、`-DBSP_MB_IWDG_ENABLE=OFF`。

## 寄存器表

所有地址为零基偏移，默认站号 1。

| 区域 | 地址 | 含义 |
|---|---|---|
| Coil | 0 | PC13 真实 LED，1=亮 |
| Coil | 1–7 | RAM 逻辑输出，用于 8 位协议验证 |
| DI | 0–1 | KEY1/KEY2 原始按下状态 |
| DI | 2 | EEPROM 在线探测结果 |
| DI | 3 | 保留 0 |
| HR | 0 | 采样模式 0–2 |
| HR | 1 | 软件采样周期 1–1000 ms |
| HR | 2 | 采样告警阈值 0–1000 |
| HR | 3 | 心跳间隔 1–1000 ms |
| HR | 4–5 | 32 位 codec scratch |
| HR | 6–7 | 32 位动态计数器高/低字，只读 |
| HR | 8–0x0B | 空洞，访问返回 02 |
| HR | 0x0C | 固件版本（V1.0 = 0x0600） |
| HR | 0x0D | 最近异常码 |
| HR | 0x0E | 成功写计数 |
| HR | 0x0F | 命令寄存器：0x00F4 故障置位、0x0000 清故障、0x00DD 卡死注入 |
| HR | 0x10–0x17 | 未映射，访问返回 02 |
| HR | 0x18–0x1F | 安全改参/状态区，见上 |
| IR | 0 | 模式及 bit8 告警 |
| IR | 1–2 | 运行时间 ms 低/高 16 位 |
| IR | 3–5 | 请求/回复/错误计数 |
| IR | 6–7 | DI/DO 位图 |

写入只读区/空洞/未映射区返回 02；参数越界返回 03 且旧值不变；FC10 多写只允许 HR0..5 且先整体校验。

## 验收

V1.0 结果：Host `HOST PASS`；Debug/Release `BUILD PASS`；双板 115200/9600 `BUS PASS`（FC08 对账、改参回滚/确认/复位持久化、IWDG 自救、180 s 稳态 25715 帧、RTT 4686/4800/4800/4719 µs、稳态零丢帧）；Stage 4 回归 21/21。完整证据与限制见 [Stage 6 / V1.0 记录](hw_verify/stage6/README.md)。
