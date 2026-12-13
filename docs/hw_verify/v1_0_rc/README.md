# V1.0-RC 工业就绪收口：站号改参、0x06 拦截、19200 分界与 Stage 5 双板回归

- 记录时间：2026-12-13 19:59–20:30（Asia/Shanghai）
- 数据口径：最终归档取自 PENDING 置位补强后的复跑（20:19–20:30）；所有 `BUS PASS` 以该次为准
- 工程：`/home/mythepsy92/program/Cube_MX/Cmake/STM32F103C8T6/Agreement/ModbusLab`
- 总线：双板 USART2 `PA2=TX` / `PA3=RX` → 自动流向 TTL↔RS485 模块，`1-3.2` 从站、`1-3.3` 主站，115200 8E1（19200/9600 为运行时切换）
- 结论：`HOST PASS` / `BUILD PASS` / `BUS PASS`（站号改参、0x06、19200、Stage 5 均完成双板实测）；测后两板已逐字节恢复测试前 128 KiB 镜像

---

## 1. 结果分栏

| 项目 | 状态 | 证据 |
|---|---|---|
| Host 单测（GCC `-Werror` + ASan/UBSan） | **HOST PASS**，0 error / 0 warning；`regmap check PASS`；结果审计 `AUDIT PASS` | `raw/host_build_run.log`、`raw/result_audit.log` |
| Debug / Release 全量构建 | **BUILD PASS**，0 error；自有代码 0 warning | `raw/build_debug.log`、`raw/build_release.log` |
| Stage 6 从站/主站、Stage 5 从站/主站构建 | **BUILD PASS**，0 error；自有代码 0 warning | `raw/build_p6_slave.log`、`raw/build_p6_master.log`、`raw/build_s5_slave.log`、`raw/build_s5_master.log` |
| **0x06** 试用窗重复改参 | **BUS PASS**：站号 1→2 的 TRIAL 窗口内，再向站号 2 发“改到 3”，返回标准异常 **0x06**（`g_mb6_busy_ex_code=6`）；目标寄存器未被覆盖；`COMMIT` 仍放行 | `raw/swd_master_p6.log` |
| **站号 1→2 不确认** | **BUS PASS**：重复请求后计时 **6805 ms**（距首次改参写入约 7.1 s）自动回滚到站号 1，40 次轮询超时后恢复通联；`g_mb6_cfg_unit=1`、回滚计数≥1 | `unit_change.csv`、`raw/swd_master_p6.log` |
| **站号 1→2 确认** | **BUS PASS**：在新站号 2 下写 `0xA5C3` 确认，10/10 次轮询成功；状态 `COMMITTED`、`unit=2` | 同上 |
| **站号复位保持** | **BUS PASS**：站号 2 下注入 IWDG 卡死，**1876 ms** 后以站号 2 恢复；`rst_cause=0x09`（IWDG+PIN）、`cfg_loaded=1` | `raw/swd_slave_stats_p6.log` |
| **恢复出厂回站号 1** | **BUS PASS**：在站号 2 下发 `0x5AFE` 后按站号 1 确认，10/10 恢复；Flash 末页读回 `unit=1, baud=115200` | `raw/swd_slave_cfg_page.log` |
| **19200 8E1 分界** | **BUS PASS**：`BRR=0x753`、`ARR=0x7D5`、T1.5=**860 µs**、T3.5=**2006 µs**；1200 帧混合 FC03/FC06 读写，**0 失败、0 超时、0 CRC、0 串口错、0 t1.5 违规**；恢复 115200 成功 | `baud_19200.csv`、`raw/swd_master_p6.log` |
| **Stage 5 双板回归（终版代码）** | **BUS PASS**：开退避后 0x01 吞吐保持 **99.0%（100/101，≥85%）**，无退避 40.5%（41/101）；0x03 恢复 **3056 ms**；高优写 20/20 插队，最大等待 56 ms、平均 24 ms；0x01/0x02 `fail=0`、队列残留 0；广播 4 节点均执行 | `stage5_regress.csv`、`raw/swd_master_s5.log`、`raw/swd_slave_s5.log` |
| Stage 6 既有项回归 | **BUS PASS**：FC08 `mismatch=0`；波特率回滚 7146 ms；9600 确认 10/10；IWDG 1994 ms；180004 ms 稳态 25715 帧、142.85 fps、0 超时/CRC/串口错 | `raw/swd_master_p6.log` |
| 测后恢复 | **PASS**：两板回写测试前备份，`Verified OK`；回读镜像与备份 `cmp` 一致 | `raw/restore_1-3.2.log`、`raw/restore_1-3.3.log` |
| KEY1 上电恢复出厂（总线） | **NOT TESTED** | 命令恢复出厂路径本轮已总线验证；按键上电路径需人工按住 KEY1 复位 |
| 19200 以外的其它非默认波特率双板实测 | **NOT TESTED**（1200/2400/4800/38400/57600） | 本轮只补测 19200；9600/115200 已在本轮 Stage 6 序列覆盖 |
| Stage 5 在 9600/19200 的双板复跑 | **NOT TESTED** | 本轮 Stage 5 回归为 115200 |
| PENDING 微秒窗口的 0x06 总线注入 | **HOST PASS / BUS NOT TESTED（单列）** | Host 已覆盖 PENDING；TRIAL 已总线实测 |

> `HOST PASS` 只代表纯 C 协议/状态机；`BUS PASS` 只代表本次 `1-3.2`/`1-3.3` 双板 `PA2/PA3` 短接线环境。没有把 Host、单板回环或历史日志当作本轮总线结果。

---

## 2. 核心代码变更与接口

### 2.1 文件清单

| 文件 | 变更 |
|---|---|
| `BSP/Inc/modbus.h`、`BSP/Src/modbus.c` | 新增 `Mb_TimingForBaud()`（纯 C，T1.5/T3.5 唯一计算源）；`MbDevice` 尾部新增 `cfg_busy`；FC06 派发层对 PENDING/TRIAL 窗口内的重复改参（`0x18/0x19/0x1B`）直接返回 `MB_EX_SLAVE_BUSY (06)`，不落目标寄存器、不清待执行命令；`COMMIT (0x1A)` 不受拦截 |
| `BSP/Src/modbus_port.c`、`BSP/Inc/modbus_port.h` | `timing_set()` 改为调用 `Mb_TimingForBaud()`；新增 `MbPort_GetTiming()` 供实验记录实际生效的 T1.5/T3.5 |
| `BSP/Src/modbus_device.c` | 改参命令入队后立即置 `cfg_busy`，并在每轮 `param_service()` 维持 `MB_PARAM_PENDING`/`MB_PARAM_TRIAL` 镜像；回滚/确认后清零，确保紧跟首帧回复的第二帧也无法绕过 0x06 |
| `BSP/Inc/modbus_stage6.h`、`BSP/Src/modbus_stage6.c` | 扩展 Stage 6 主站脚本：0x06 重复改参、站号 1→2 不确认回滚、站号 2 确认+复位保持、恢复出厂回站号 1、19200 提交+1200 帧读写+恢复 115200；新增 28 个 SWD 可读结果 |
| `tools/regmap.json`、`tools/regmap_gen.py` | 新增单一数据源点表与零第三方依赖生成器：生成 `BSP/Inc/modbus_regmap_gen.h` 与 `docs/protocol_regmap.md`；`--check` 校验 JSON、`modbus.h` 与生成文件三者一致 |
| `BSP/Inc/modbus_regmap_gen.h`（生成） | 地址/范围宏、与 `modbus.h` 的 `_Static_assert`、可选行为表 `g_mb_regmap[]` |
| `docs/protocol_regmap.md`（生成） | 面向客户/上位机的线圈、离散输入、输入寄存器、保持寄存器、异常码、改参流程、三档波特率定时表 |
| `tests/host/test_modbus.c`、`tests/host/README.md` | 新增 0x06 状态机测试、19200 T1.5/T3.5 断言、点表宏/权限行为一致性测试；Host 构建命令加入 `regmap_gen.py --check` |

### 2.2 0x06 接口语义

```c
/* modbus.h: appended device state */
uint8_t cfg_busy;   /* 1 while a change is PENDING or in TRIAL */

/* modbus.c: FC06 dispatch, before 0x18/0x19/0x1B handling */
if (dev->cfg_busy &&
    (address == MB_HR_CFG_BAUD || address == MB_HR_CFG_UNIT ||
     address == MB_HR_CFG_FACTORY)) {
    ex = MB_EX_SLAVE_BUSY;   /* 0x06, no target mutation */
}
```

| 场景 | 旧行为 | V1.0-RC 行为 |
|---|---|---|
| TRIAL 内再写 `HR0x18/0x19/0x1B` | FC06 回显成功，但 `MbParam_Request` 拒绝，主站误判 | 5 字节异常帧，`fc|0x80` + `0x06`；`holding[]` 与 `cfg_cmd` 不变 |
| PENDING 内再写 | 同上 | 同样返回 `0x06`（设备层在命令入队后立即置位，不等下一轮 service） |
| TRIAL 内写 `HR0x1A=0xA5C3` | 放行 | 仍然放行，用于确认 |
| 窗口结束/确认后 | — | `cfg_busy=0`，正常接受新请求 |

### 2.3 点表生成器

```sh
python3 tools/regmap_gen.py          # 生成头文件与协议点表
python3 tools/regmap_gen.py --check  # 失败时非 0 退出
```

- `tools/regmap.json` 描述 4 个分区共 52 个条目、8 个边界宏、版本/默认值/三档定时。
- `--check` 双向校验：`modbus.h` 中每个 `MB_HR_*` 地址宏必须在 JSON 中且值一致；JSON 中不能有 `modbus.h` 不存在的地址宏；`MB_COIL_COUNT/MB_DI_COUNT/MB_INPUT_COUNT/MB_HOLDING_COUNT`、`MB_HR_FW_VERSION`、默认站号/波特率逐项比对。
- Host 测试定义 `MB_REGMAP_CHECK` 与 `MB_REGMAP_EMIT_TABLE`：前者做编译期 `_Static_assert`，后者逐项验证线圈/离散输入/输入寄存器读、保持寄存器 RO 写返回 02、RW/WO 写回显、空洞/未映射读返回 02。

### 2.4 Stage 6 新增 SWD 结果（节选）

| 符号 | 含义 |
|---|---|
| `g_mb6_busy_ex_ok` / `g_mb6_busy_ex_code` | TRIAL 内重复改参得到 0x06 |
| `g_mb6_unit_rollback_ok/_ms/_timeouts` | 站号不确认回滚结果与耗时 |
| `g_mb6_unit_confirm_ok/_polls` | 新站号确认与轮询 |
| `g_mb6_unit_reset_ok/_ms/_timeouts` | 站号下 IWDG 复位恢复 |
| `g_mb6_unit_after_reset/_rst_cause` | 复位后站号与 RCC->CSR 映射 |
| `g_mb6_unit_factory_ok` | 恢复出厂回站号 1 |
| `g_mb6_p19200_*` | 19200 的 BRR/ARR/T1.5/T3.5、帧数、超时/CRC/串口错/t1.5、恢复结果 |

---

## 3. 编译与实测记录

### 3.1 复现命令

```sh
python3 tools/regmap_gen.py --check
gcc -std=c11 -Wall -Wextra -Werror -fsanitize=address,undefined \
  -I BSP/Inc BSP/Src/modbus.c BSP/Src/modbus_master.c BSP/Src/modbus_codec.c \
  BSP/Src/modbus_sched.c BSP/Src/modbus_router.c BSP/Src/modbus_rtt.c \
  BSP/Src/modbus_param.c tests/host/test_modbus.c -o build/v10_host/test_modbus
./build/v10_host/test_modbus

cmake -S . -B build/v10_debug   -G Ninja -DCMAKE_TOOLCHAIN_FILE=cmake/gcc-arm-none-eabi.cmake -DCMAKE_BUILD_TYPE=Debug
cmake -S . -B build/v10_release -G Ninja -DCMAKE_TOOLCHAIN_FILE=cmake/gcc-arm-none-eabi.cmake -DCMAKE_BUILD_TYPE=Release
cmake -S . -B build/v10_p6_slave -G Ninja -DCMAKE_TOOLCHAIN_FILE=cmake/gcc-arm-none-eabi.cmake \
  -DCMAKE_BUILD_TYPE=Debug -DBSP_MODBUS_SLAVE_UI=OFF -DBSP_MB_IWDG_ENABLE=ON
cmake -S . -B build/v10_p6_master -G Ninja -DCMAKE_TOOLCHAIN_FILE=cmake/gcc-arm-none-eabi.cmake \
  -DCMAKE_BUILD_TYPE=Debug -DBSP_MODBUS_MASTER_TEST=ON -DBSP_MB_P6_TEST=ON
cmake -S . -B build/v10_s5_slave -G Ninja -DCMAKE_TOOLCHAIN_FILE=cmake/gcc-arm-none-eabi.cmake \
  -DCMAKE_BUILD_TYPE=Debug -DBSP_MODBUS_SLAVE_UI=OFF -DBSP_MB_MULTI_SLAVE=ON -DBSP_MB_IWDG_ENABLE=ON
cmake -S . -B build/v10_s5_master -G Ninja -DCMAKE_TOOLCHAIN_FILE=cmake/gcc-arm-none-eabi.cmake \
  -DCMAKE_BUILD_TYPE=Debug -DBSP_MODBUS_MASTER_TEST=ON -DBSP_MB_SCHED_TEST=ON
```

烧录与 SWD 采样：

```sh
openocd -f interface/stlink.cfg -f target/stm32f1x.cfg \
  -c "adapter usb location 1-3.2" \
  -c "program build/v10_p6_slave/STM32-ModbusLab.elf verify reset exit"
openocd -f interface/stlink.cfg -f target/stm32f1x.cfg \
  -c "adapter usb location 1-3.3" \
  -c "program build/v10_p6_master/STM32-ModbusLab.elf verify reset exit"

python3 tools/hw/stage6_dump.py --location 1-3.3 \
  --elf build/v10_p6_master/STM32-ModbusLab.elf --resume \
  --symbol g_mb6_done --symbol g_mb6_p19200_frames ...
```

### 3.2 0x06 与站号改参

| 场景 | 过程 | 结果 |
|---|---|---|
| TRIAL 内重复改参 | 115200 下站号 1→2；300 ms 后向站号 2 发“改到 3” | 返回异常 **06**；`g_mb6_busy_ex_ok=1`、`code=6`；站号仍 2、状态 TRIAL |
| 不确认回滚 | 继续轮询站号 1 | 重复请求后计时 **6805 ms**（距首次写入约 7.1 s）站号 1 恢复；40 次超时；`unit=1`、`rollbacks>=1` |
| 确认新站号 | 站号 1→2；在新站号 2 写 `0xA5C3` | 10/10 次站号 2 轮询成功；`state=COMMITTED`、`unit=2` |
| IWDG 复位保持 | 站号 2 下写 `CMD=0x00DD` | **1876 ms** 后以站号 2 恢复；11 次超时；`rst_cause=0x09`；SWD `cfg_loaded=1` |
| 恢复出厂 | 站号 2 下发 `0x5AFE`，按站号 1 确认 | 10/10 站号 1 轮询成功；Flash 末页 `magic=MBC6, version=6, unit=1, baud=115200` |

Flash 末页原始字：`0x4D424336 0x00010006 0x0001C200 0x0000159D`（magic/version+unit/baud/CRC）。

### 3.3 19200 8E1 分界

| 项目 | 数值 |
|---|---:|
| 字符时间（11 bit） | 573 µs |
| T1.5 | **860 µs**（`(15*573+9)/10`） |
| T3.5 | **2006 µs**（`(35*573+9)/10`） |
| USART2 BRR | `0x753`（1875，36 MHz / 1875 = 19200） |
| TIM3 ARR | `0x7D5`（2005，t3.5=2006 µs） |
| 连续帧 | **1200**（600 次 FC03 + 600 次 FC06） |
| 失败 / 超时 / CRC / 串口错 / t1.5 违规 | **0 / 0 / 0 / 0 / 0** |
| 恢复 115200 | 确认 10/10 成功 |

19200 是规范分界点：`Mb_TimingForBaud()` 使用 `baud > 19200` 判断，19200 仍走 1.5/3.5 字符分支；38400 以上走固定 750/1750 µs + 1 字符保护。Host 断言了 9600/19200/38400/115200 四档值（`1719/4011`、`860/2006`、`1037/2037`、`846/1846`）。

### 3.4 Stage 5 双板回归（终版代码）

| 窗口（10 s） | 0x01 成功 | 0x01 保持率 |
|---|---:|---:|
| 全在线基线 | **101** | 100% |
| 0x03 离线、关闭退避 | **41** | **40.5%** |
| 0x03 离线、开启退避 | **100** | **99.0%** (目标 ≥85%) |

| 项目 | 数值 |
|---|---:|
| 0x03 恢复在线 | `recover_ok=1`，**3056 ms** |
| 高优写 | 21 次入队，20 次完成；20/20 观察到插队；最大 56 ms、平均 24 ms |
| 坏 CRC / 错站号 | 拦截 5 / 6；0x01 窗口成功 45 / 45 |
| 0x02 Busy | 0x01 成功 45，未误判离线 |
| 节点失败 | 0x01=0、0x02=0（0x03 离线 52、0x04 注入 12 为预期） |
| 写队列残留 | 0 |
| 广播 | 1 帧；从站 `broadcast_writes=4`；4 个节点 HR1 均读回 42；主站零回复 |
| 账目 | 从站 `frames_rx=2239`（主站 2236 + 3 次广播展开）；`requests=2187`、`responses=2183`、`errors=11` |

### 3.5 Stage 6 既有项回归（终版代码）

| 项目 | 数值 |
|---|---:|
| FC08 最终快照 | `26936/26936`，与从站 SWD `frames_rx/requests` 完全一致；`mismatch=0` |
| 波特率 115200→9600 不确认 | **7146 ms** 回滚 |
| 9600 确认 | 10/10；`state=COMMITTED` |
| IWDG 卡死恢复 | **1994 ms**；`rst_cause=0x09` |
| 稳态 | 180004 ms；25715 帧；142.85 fps；超时/CRC/串口错 0 |
| RTT | min 4686 / p50 4800 / p99 4800 / max 4718 µs（p50/p99 为桶上沿） |
| 主站总账 | `master_requests=27219`、`master_ok=27104`、超时 104、异常 3、广播 8；104 = 42（波特率回滚）+ 40（站号回滚）+ 11（波特率 IWDG）+ 11（站号 IWDG） |

### 3.6 测后恢复

- 两板测试前 128 KiB 备份：`/tmp/v10rc_backup_1-3.2.bin`、`/tmp/v10rc_backup_1-3.3.bin`。
- 回写后 OpenOCD `Verified OK`；再次 dump 并 `cmp`，两板均逐字节一致（MD5 `3418b649…`、`4a584f7c…`）。
- 两板已回到测试前固件，未留在实验镜像。

---

## 4. 关键参数与资源

### 4.1 参数

| 参数 | 值 |
|---|---|
| 试用窗 | 7000 ms（可配 5000–10000 ms） |
| 0x06 拦截范围 | `HR0x18` 波特率、`HR0x19` 站号、`HR0x1B` 恢复出厂；`HR0x1A` 确认放行 |
| 站号范围 | 1..247 |
| 19200 定时 | T1.5=860 µs、T3.5=2006 µs；BRR=`0x753`、ARR=`0x7D5` |
| 9600 定时 | T1.5=1719 µs、T3.5=4011 µs；BRR=`0xEA6`、ARR=`0xFAA` |
| 115200 定时 | T1.5=846 µs、T3.5=1846 µs；BRR=`0x139`、ARR=`0x735` |
| 帧间隔保护 | Stage 5 调度器 5 ms |
| 高优写队列 | 深度 8 |
| IWDG | 1400 ms 标称 |

### 4.2 资源（V1.0-RC）

| 构建 | Flash | RAM | `g_mb_stats` |
|---|---:|---:|---|
| Debug 默认从站（UI 开） | 34860 B / **53.19%** | 5544 B / **27.07%** | `0x20000728` |
| Release 默认从站（UI 开） | 20460 B / **31.22%** | 5536 B / **27.03%** | `0x20000720` |
| Debug Stage 6 从站 | 30580 B / **46.66%** | 5128 B / **25.04%** | `0x2000058C` |
| Debug Stage 6 主站 | 34128 B / **52.08%** | 5776 B / **28.20%** | `0x2000058C` |
| Stage 5 4 节点从站 | 30160 B / **46.02%** | 5808 B / **28.36%** | `0x2000058C` |
| Stage 5 调度主站 | 29992 B / **45.76%** | 5728 B / **27.97%** | `0x2000058C` |

`g_mb_stats` 仍为 **264 B**（`0x108`），字段顺序未变；新增的 `cfg_busy` 属于 `MbDevice`，不进入统计结构。全部构建 Flash ≤ 80%、RAM ≤ 80%。完整表见 `resources.csv`。

---

## 5. 证据文件

| 文件 | 内容 |
|---|---|
| `raw/host_build_run.log` | `regmap_gen.py --check`、GCC `-Werror`/ASan/UBSan 构建与运行 |
| `raw/result_audit.log` | `tools/hw/v10rc_audit.py` 对全部 SWD 结果与 CSV 列数的自动化复核（`AUDIT PASS`） |
| `raw/build_*.log` | 6 个 profile 的完整构建输出 |
| `raw/backup_*.log` / `raw/restore_*.log` | 备份、回写、回读校验 |
| `raw/flash_*.log` | 4 次烧录的 `Verified OK` |
| `raw/swd_master_p6.log` | Stage 6 全部 SWD 结果 |
| `raw/swd_slave_stats_p6.log` | 从站 `g_mb_stats`（`cfg_loaded=1`、`rst_iwdg=1`） |
| `raw/swd_final_snapshot_p6.log` | FC08 最终 7 字快照，与从站 26936 对账 |
| `raw/swd_slave_cfg_page.log` | 恢复出厂后的 Flash 配置页 |
| `raw/swd_master_s5.log`、`raw/swd_slave_s5.log` | Stage 5 主/从结果 |
| `raw/swd_router_hr1_s5.log` | 广播后 4 节点 HR1=42 |
| `unit_change.csv`、`baud_19200.csv`、`stage5_regress.csv`、`resources.csv`、`summary.csv` | 归档数据 |

点表交付：`docs/protocol_regmap.md`（生成）与 `BSP/Inc/modbus_regmap_gen.h`（生成），单一数据源 `tools/regmap.json`。

---

## 6. 已知限制与下一步待办（仅代码侧）

1. **PENDING 微窗口的总线级 0x06 注入未单独构造**：设备层 `cfg_busy` 已覆盖 PENDING，Host 用例验证；TRIAL 窗口已双板实测。若要在总线上复现 PENDING，需要在“FC06 回复已发、端口尚未切换”的微秒级窗口插入一帧，当前脚本没有该注入点。
2. **Flash 提交窗口未队列化**：末页擦除/编程期间 CPU 停顿，落在该窗口的帧可能丢失；当前靠 7000 ms 试用窗与主站重试容忍，未做提交期收发队列。
3. **p50/p99 是直方图桶上沿**：100 µs 分辨率足以覆盖 115200 稳态，但不是精确次序统计量；需要更细粒度可增加桶数或 P² 分位数。
4. **FC08 标准子功能为 16 位**：超过 65535 截断是规范行为；长跑绝对计数需使用厂商扩展 `0x00F0` 的 32 位快照。
5. **Stage 5 故障注入仍是固件内置场景**：`g_mbrtr_cfg` 只覆盖延迟、Busy、离线、坏 CRC、错站号；更复杂的多节点抢占/长帧组合尚未脚本化。

**封盘判断**：本轮要求的 HOST / BUILD / 双板 BUS（0x06、站号改参、19200、Stage 5 回归）全部通过，资源与 `g_mb_stats` 布局未越界；上述 5 项均为 V1.0 之后的加固项，不阻塞 V1.0 正式封盘。KEY1 上电恢复出厂与其它非默认波特率属于测试覆盖项，已单列在 §1 的 `NOT TESTED`，不影响本轮代码就绪结论。
