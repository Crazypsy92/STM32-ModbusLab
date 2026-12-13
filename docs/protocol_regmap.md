# STM32-ModbusLab 从站协议点表（V1.0-RC）

> 本文件由 `tools/regmap_gen.py` 从 `tools/regmap.json` 生成，请勿手工编辑。
> 修改点表时改 JSON，然后执行 `python3 tools/regmap_gen.py`；一致性检查用 `python3 tools/regmap_gen.py --check`。

## 1. 通信参数

| 项目 | 值 |
|---|---|
| 物理层 | RS485，两线差分，自动流向收发器 |
| 串口 | USART2，`PA2=TX` / `PA3=RX` |
| 默认站号 | 1（1..247 可在线修改） |
| 默认波特率 | 115200 8E1（8 数据位、偶校验、1 停止位） |
| 帧格式 | Modbus RTU，CRC-16/MODBUS，低字节先发 |
| 单帧长度 | 4..256 字节 |
| 固件版本寄存器 | HR0x000C = 0x0600 |

## 2. 功能码

| 功能码 | 名称 | 支持范围 |
|---|---|---|
| 0x01 | Read Coils | 0x0000..0x0007 |
| 0x02 | Read Discrete Inputs | 0x0000..0x0003 |
| 0x03 | Read Holding Registers | 0x0000..0x001F（见分区） |
| 0x04 | Read Input Registers | 0x0000..0x0007 |
| 0x05 | Write Single Coil | 0x0000..0x0007 |
| 0x06 | Write Single Register | 参数区与安全改参区 |
| 0x0F | Write Multiple Coils | 0x0000..0x0007 |
| 0x10 | Write Multiple Registers | 仅参数区 0x0000..0x0005 |
| 0x08 | Diagnostics | 0x0000/0x000A..0x000F，厂商 0x00F0 快照 |

## 3. 线圈（FC01/05/0F）

| 地址 | 宏 | 权限 | 说明 |
|---:|---|---|---|
| 0x0000 | `MB_RMAP_CO_LED` | RW | PC13 板载 LED 输出镜像（低电平点亮）；写 1 点亮，写 0 熄灭 |
| 0x0001 | `MB_RMAP_CO_FIXTURE1` | RW | RAM 测试位 1，复位后清零 |
| 0x0002 | `MB_RMAP_CO_FIXTURE2` | RW | RAM 测试位 2，复位后清零 |
| 0x0003 | `MB_RMAP_CO_FIXTURE3` | RW | RAM 测试位 3，复位后清零 |
| 0x0004 | `MB_RMAP_CO_FIXTURE4` | RW | RAM 测试位 4，复位后清零 |
| 0x0005 | `MB_RMAP_CO_FIXTURE5` | RW | RAM 测试位 5，复位后清零 |
| 0x0006 | `MB_RMAP_CO_FIXTURE6` | RW | RAM 测试位 6，复位后清零 |
| 0x0007 | `MB_RMAP_CO_FIXTURE7` | RW | RAM 测试位 7，复位后清零 |

## 4. 离散输入（FC02）

| 地址 | 宏 | 权限 | 说明 |
|---:|---|---|---|
| 0x0000 | `MB_RMAP_DI_KEY1` | RO | KEY1 按下=1，松开=0 |
| 0x0001 | `MB_RMAP_DI_KEY2` | RO | KEY2 按下=1，松开=0 |
| 0x0002 | `MB_RMAP_DI_AT24_ONLINE` | RO | AT24xx EEPROM 在线=1 |
| 0x0003 | `MB_RMAP_DI_RESERVED` | RO | 保留，固定为 0 |

## 5. 输入寄存器（FC04）

| 地址 | 宏 | 权限 | 说明 |
|---:|---|---|---|
| 0x0000 | `MB_RMAP_IR_ENABLE_MIRROR` | RO | HR0 使能值（0..2）；bit8=过采样计数超过 HR2 阈值 |
| 0x0001 | `MB_RMAP_IR_TICK_LO` | RO | 系统毫秒计时低 16 位 |
| 0x0002 | `MB_RMAP_IR_TICK_HI` | RO | 系统毫秒计时高 16 位 |
| 0x0003 | `MB_RMAP_IR_REQUESTS_LO` | RO | 从站有效请求计数低 16 位 |
| 0x0004 | `MB_RMAP_IR_RESPONSES_LO` | RO | 从站回复计数低 16 位 |
| 0x0005 | `MB_RMAP_IR_ERRORS_LO` | RO | 从站错误计数低 16 位 |
| 0x0006 | `MB_RMAP_IR_DISCRETE_MIRROR` | RO | 离散输入位图镜像 |
| 0x0007 | `MB_RMAP_IR_COILS_MIRROR` | RO | 线圈位图镜像 |

## 6. 保持寄存器（FC03/06/10）

| 地址 | 宏 | 权限 | 范围/默认 | 说明 |
|---:|---|---|---|---|
| 0x0000 | `MB_HR_ENABLE` | RW | 0..2（默认 1） | 采样使能：0=停用，非 0=启用（允许 0..2） |
| 0x0001 | `MB_HR_PERIOD` | RW | 1..1000（默认 10） | 采样周期，单位 ms |
| 0x0002 | `MB_HR_THRESHOLD` | RW | 0..1000（默认 500） | 过采样阈值，超过后 IR0 的 bit8 置 1 |
| 0x0003 | `MB_HR_HEARTBEAT` | RW | 1..1000（默认 100） | 心跳周期，单位 ms |
| 0x0004 | `MB_HR_SCRATCH_HI` | RW | 0..65535（默认 0） | 32 位 scratch 高字，任意位型 |
| 0x0005 | `MB_HR_SCRATCH_LO` | RW | 0..65535（默认 0） | 32 位 scratch 低字，任意位型 |
| 0x0006 | `MB_HR_COUNTER_HI` | RO | 只读 | 32 位动态计数器高字；与 HR7 同一请求内原子快照 |
| 0x0007 | `MB_HR_COUNTER_LO` | RO | 只读 | 32 位动态计数器低字；与 HR6 同一请求内原子快照 |
| 0x0008 | — | — | — | 保留空洞首地址；任何读写或跨区访问返回异常 02 |
| 0x0009 | — | — | — | 保留空洞；访问返回异常 02 |
| 0x000A | — | — | — | 保留空洞；访问返回异常 02 |
| 0x000B | — | — | — | 保留空洞末地址；访问返回异常 02 |
| 0x000C | `MB_HR_STATUS_FW` | RO | 0..65535 | 固件/阶段版本，V1.0-RC = 0x0600 |
| 0x000D | `MB_HR_STATUS_LAST_EX` | RO | 0..4 | 最近一次异常码；0 表示无异常 |
| 0x000E | `MB_HR_STATUS_WRITES` | RO | 0..65535 | 成功写请求累计数（16 位回绕） |
| 0x000F | `MB_HR_CMD` | WO | 枚举 0x0000..0x00F4 | 测试命令：0x00F4=置故障 04，0x0000=清除故障，0x00DD=注入主循环卡死；读回 0 |
| 0x0010 | — | — | — | 未映射区首地址；访问返回异常 02（Stage 4 回归固定行为） |
| 0x0011 | — | — | — | 未映射区；访问返回异常 02 |
| 0x0012 | — | — | — | 未映射区；访问返回异常 02 |
| 0x0013 | — | — | — | 未映射区；访问返回异常 02 |
| 0x0014 | — | — | — | 未映射区；访问返回异常 02 |
| 0x0015 | — | — | — | 未映射区；访问返回异常 02 |
| 0x0016 | — | — | — | 未映射区；访问返回异常 02 |
| 0x0017 | — | — | — | 未映射区末地址；访问返回异常 02 |
| 0x0018 | `MB_HR_CFG_BAUD` | RW | 12..1152（默认 1152） | 目标波特率代码 baud/100；白名单 1200..115200（12..1152） |
| 0x0019 | `MB_HR_CFG_UNIT` | RW | 1..247（默认 1） | 目标站号 1..247 |
| 0x001A | `MB_HR_CFG_COMMIT` | WO | 仅写 0xA5C3 | 试用窗确认魔数 0xA5C3；读回 0 |
| 0x001B | `MB_HR_CFG_FACTORY` | WO | 仅写 0x5AFE | 恢复出厂魔数 0x5AFE（站号 1 / 115200）；读回 0 |
| 0x001C | `MB_HR_STATUS_CFG_STATE` | RO | 0..2 | 改参状态：0=IDLE，1=TRIAL，2=COMMITTED |
| 0x001D | `MB_HR_STATUS_CFG_ROLLBACKS` | RO | 0..65535 | 试用窗超时回滚次数 |
| 0x001E | `MB_HR_STATUS_CFG_COMMITS` | RO | 0..65535 | 改参确认次数（本次上电以来） |
| 0x001F | `MB_HR_STATUS_RST_CAUSE` | RO | 0..65535 | 上电锁存的 RCC->CSR 映射：IWDG=0x08、PIN=0x01、POR=0x02、SW=0x04 |

### 6.1 分区边界宏

| 宏 | 值 | 说明 |
|---|---:|---|
| `MB_HR_PARAM_FIRST` | 0x0000 | 读写参数区首地址 |
| `MB_HR_PARAM_LAST` | 0x0005 | 读写参数区末地址 |
| `MB_HR_READ_FIRST` | 0x0000 | FC03 可读区首地址 |
| `MB_HR_READ_LAST` | 0x001F | FC03 可读区末地址 |
| `MB_HR_HOLE_FIRST` | 0x0008 | 空洞首地址（与 HOLE0 同一地址） |
| `MB_HR_HOLE_LAST` | 0x000B | 空洞末地址（与 HOLE3 同一地址） |
| `MB_HR_UNMAPPED_FIRST` | 0x0010 | 未映射区首地址（与 UNMAPPED0 同一地址） |
| `MB_HR_UNMAPPED_LAST` | 0x0017 | 未映射区末地址（与 UNMAPPED7 同一地址） |

## 7. 异常码

| 码 | 名称 | 触发条件 |
|---|---|---|
| 0x01 | Illegal Function | 不支持的 FC 或 FC08 子功能 |
| 0x02 | Illegal Data Address | 只读区写、空洞、未映射区、跨区访问、广播改参 |
| 0x03 | Illegal Data Value | 参数超出范围、坏魔数、非法波特率/站号 |
| 0x04 | Slave Device Failure | 测试命令置位的锁存故障（仅清除命令放行） |
| 0x06 | Slave Device Busy | 改参 PENDING/TRIAL 窗口内再次请求改站号/波特率/恢复出厂 |

## 8. 安全改参流程

1. 主站用 FC06 写 HR0x0018（波特率代码 `baud/100`）或 HR0x0019（站号）或 HR0x001B（恢复出厂魔数 0x5AFE）。
2. 从站先正常回显 FC06，然后等回复帧发送完成、UART 空闲后切换到新参数，并开启 7000 ms 试用窗（HR0x001C=1）。
3. 试用窗内且在新参数下写 HR0x001A=0xA5C3 确认；从站进入 COMMITTED 并把配置写入末页 Flash。
4. 试用窗内未确认则自动回滚到旧参数；HR0x001D 回滚计数加 1。
5. 窗口内再次请求改参（HR0x0018/0019/001B）直接返回异常 06，不会覆盖当前目标。确认命令 HR0x001A 不受 06 拦截。
6. 复位/掉电后从站从末页配置启动；HR0x001F 给出本次复位原因映射。

## 9. 波特率与帧定时

8E1 每字符 11 bit。`≤19200` 按 1.5/3.5 字符时间计算；`>19200` 使用规范固定值 750/1750 µs 并加 1 个字符的接收保护。19200 是分界点，仍走 1.5/3.5 字符分支。

| 波特率 | BRR（36 MHz APB1） | 字符时间 | T1.5 | T3.5 | 规则 |
|---:|---:|---:|---:|---:|---|
| 9600 | 0xEA6（3750） | 1146 µs | 1719 µs | 4011 µs | 1.5/3.5 字符时间 |
| 19200 | 0x753（1875） | 573 µs | 860 µs | 2006 µs | 1.5/3.5 字符时间 |
| 38400 | 0x3AA（938） | 287 µs | 1037 µs | 2037 µs | 固定 750/1750 µs + 1 字符接收保护 |
| 115200 | 0x139（313） | 96 µs | 846 µs | 1846 µs | 固定 750/1750 µs + 1 字符接收保护 |

> 定时值是固件按上述公式计算并写入 USART2->BRR / TIM3->ARR 的参数，不是示波器边沿测量值。

