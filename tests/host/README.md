# Host 测试（纯 C）

在仓库根目录执行：

```sh
python3 tools/regmap_gen.py          # 由 tools/regmap.json 生成点表
python3 tools/regmap_gen.py --check  # 校验 JSON / modbus.h / 生成文件一致
mkdir -p build/host
cc -std=c11 -Wall -Wextra -Werror -fsanitize=address,undefined \
  -I BSP/Inc BSP/Src/modbus.c BSP/Src/modbus_master.c \
  BSP/Src/modbus_codec.c BSP/Src/modbus_sched.c BSP/Src/modbus_router.c \
  BSP/Src/modbus_rtt.c BSP/Src/modbus_param.c \
  tests/host/test_modbus.c -o build/host/test_modbus
./build/host/test_modbus
```

覆盖内容：

- CRC-16/MODBUS 标准向量与低字节先发；
- ADU 最短 4 B、最长 256 B、截断、越界、CRC 错包；
- FC01/02/03/04/05/06/0F/10 的正常请求/响应；
- 异常 01/02/03/04（04 通过故障注入），异常帧布局；
- 广播 `0x00` 写执行且零回复、广播读静默、异站号静默；
- FC10 多写全量预校验后再提交，失败不产生部分写入；
- `g_mb_stats` 前 3 个历史字段与全部 Stage 4/Stage 5 尾部字段的编译期偏移断言（`snapshot_reads@88` … `sched_queue_drops@172`，`sizeof==176`）；
- 4 种 32 位字节序 `ABCD/CDAB/BADC/DCBA` 的 uint32/int32/float 编解码与边界往返；
- 工业寄存器分区：只读区/空洞/跨区写返回 02，超范围值返回 03 且旧值不变，多写不部分提交；
- `HR6/HR7` 单请求单快照：对抗性计数器钩子若被调用两次即会撕裂，测试强制校验只调用一次；
- 命令寄存器触发异常 04 及故障清除后恢复；
- 非阻塞主站状态机：正常/异常/超时/CRC/站号/FC/坏长度/发送失败/广播/连续 100 次事务；
- **Stage 5 4 逻辑从站路由器**：0x01/0x02/0x03/0x04 独立映射；0x02 延迟与 Busy 0x06；0x03 静默；0x04 坏 CRC/错站号；广播写 4 节点；命令寄存器广播与单播回显；
- **Stage 5 调度器**：高优写插入到已到期轮询之前、写等待延迟统计、队列上限；3 次失败判离线、500 ms/1 s/2 s 退避阶梯、探活成功恢复；坏 CRC/错站号只归因当前事务，0x01 轮询不受污染，队列不泄漏。
- **Stage 6 FC08**：0x0000 原样回显、0x000A 清零、0x000B~0x000F 五项计数、未知子功能异常 01、32 位实验室原子快照；广播配置写入被拒绝；改参寄存器/提交/恢复出厂/状态区语义。
- **Stage 6 RTT 直方图**：80 桶微秒直方图、min/max/p50/p99、溢出、主站单事务采样与 `g_mb_stats` 镜像。
- **Stage 6 安全改参状态机**：预提交→应用→5~10 s 试用窗、确认提交、超时回滚、应用失败重试、持久化失败计数、恢复出厂路径。
- **V1.0-RC 0x06 拦截**：PENDING/TRIAL 窗口内重复申请改波特率/站号/恢复出厂返回 `MB_EX_SLAVE_BUSY (06)`，目标寄存器与待执行命令保持不变；确认命令 `0x1A` 仍放行。
- **V1.0-RC 19200 分界**：`Mb_TimingForBaud()` 钉住 9600/19200/38400/115200 的 T1.5/T3.5；19200 仍走 1.5/3.5 字符分支，38400 以上走固定 750/1750 µs。
- **V1.0-RC 点表一致性**：`tools/regmap.json` 为单一数据源；生成的宏与 `modbus.h` 做 `_Static_assert`，生成表逐项验证线圈/离散输入/输入寄存器/保持寄存器的地址与权限行为，`regmap_gen.py --check` 再校验 JSON、`modbus.h` 与生成文件三者一致。
- `g_mb_stats` 末尾新增 22 个 Stage 6 字段（偏移 176~260），`sizeof==264` 由 `_Static_assert` 冻结。

本测试只覆盖纯 C 协议、路由与调度状态机，不包含 USART2/TIM3、ARM 启动、RS485 物理层或双板总线。
`HOST PASS` 不等于 `BUS PASS`。
