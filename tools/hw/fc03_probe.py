#!/usr/bin/env python3
"""Modbus RTU FC03 probe for STM32-ModbusLab (USART2 PA2/PA3, 115200 8E1, unit 1).

纯标准库实现（termios），不依赖 pyserial/pymodbus，便于在裸 Linux 上直接跑。
只有在收到并校验通过一帧 CRC 正确的响应时，才输出 BUS PASS；其余情况输出
NOT TESTED / BLOCKED 并给出退出码，绝不把"未执行"写成"通过"。

判据（与工程基线一致）：
  - 物理层：USB-RS485 适配器接板的 A+/B- 与共地（115200 8E1）；
    该脚本不经 MCU 的 TTL 侧，不能替代双板 PA2/PA3 总线实测
  - 串口：115200、8 数据位、偶校验、1 停止位、无流控
  - 从站地址：1
  - 帧边界：发送前静默 >= t3.5（115200 下按 Modbus 规范取 1.75 ms 固定值，
    固件侧实际在最后一字符后约 1846 us 关帧）

用法：
  python3 tools/hw/fc03_probe.py --list-ports
  python3 tools/hw/fc03_probe.py --self-test
  python3 tools/hw/fc03_probe.py --dry-run
  python3 tools/hw/fc03_probe.py --port /dev/ttyUSB0
  python3 tools/hw/fc03_probe.py --port /dev/ttyUSB0 --addr 0 --count 2 --expect 1,10

退出码：
  0 BUS PASS（响应 CRC/站号/功能码/字节数全部校验通过）
  1 参数或环境错误
  2 端口不存在（BLOCKED）
  3 超时/无响应（NOT TESTED）
  4 收到数据但格式/CRC/内容不符（FAIL）
"""

import argparse
import glob
import os
import select
import sys
import termios
import time

T3_5_S = 0.00175 + 0.00010   # 115200 下 Modbus 规范 t3.5 = 1.75 ms，附加 0.1 ms 余量
SLAVE_DEFAULT = 1


def crc16_modbus(data):
    """CRC-16/MODBUS：初值 0xFFFF，反射多项式 0xA001，结果低字节先发。"""
    crc = 0xFFFF
    for byte in data:
        crc ^= byte
        for _ in range(8):
            crc = (crc >> 1) ^ 0xA001 if crc & 1 else crc >> 1
    return crc


def with_crc(payload):
    crc = crc16_modbus(payload)
    return bytes(payload) + bytes((crc & 0xFF, crc >> 8))


def check_crc(frame):
    return len(frame) >= 4 and crc16_modbus(frame[:-2]) == (frame[-2] | (frame[-1] << 8))


def build_fc03(slave, addr, count):
    return with_crc((slave, 0x03, addr >> 8, addr & 0xFF, count >> 8, count & 0xFF))


def found_ports():
    ports = []
    for pattern in ("/dev/ttyUSB*", "/dev/ttyACM*", "/dev/serial/by-id/*"):
        ports.extend(sorted(glob.glob(pattern)))
    return ports


def open_8e1(port, timeout):
    """115200 8E1，raw 模式，无流控；返回 fd。"""
    fd = os.open(port, os.O_RDWR | os.O_NOCTTY | os.O_NONBLOCK)
    attrs = termios.tcgetattr(fd)
    # 输入：关软流控/换行转换，忽略偶发校验错字符（IGNPAR）
    attrs[0] &= ~(termios.IGNBRK | termios.BRKINT | termios.PARMRK | termios.ISTRIP |
                  termios.INLCR | termios.IGNCR | termios.ICRNL | termios.IXON)
    attrs[0] |= termios.IGNPAR
    # 输出：原始字节
    attrs[1] &= ~termios.OPOST
    # 控制：8 数据位 + 偶校验 + 1 停止位 + 使能接收
    attrs[2] &= ~(termios.CSIZE | termios.PARENB | termios.CSTOPB | termios.CRTSCTS)
    attrs[2] |= termios.CS8 | termios.CREAD | termios.CLOCAL | termios.PARENB
    # 本地：非规范、无回显、无信号
    attrs[3] &= ~(termios.ECHO | termios.ECHONL | termios.ICANON |
                  termios.ISIG | termios.IEXTEN)
    attrs[4] = termios.B115200
    attrs[5] = termios.B115200
    attrs[6][termios.VMIN] = 0
    attrs[6][termios.VTIME] = 0
    termios.tcsetattr(fd, termios.TCSANOW, attrs)
    termios.tcflush(fd, termios.TCIOFLUSH)
    return fd


def transact(fd, request, timeout):
    time.sleep(T3_5_S)                    # 发送前总线静默 >= t3.5
    os.write(fd, request)
    deadline = time.monotonic() + timeout
    buf = bytearray()
    while time.monotonic() < deadline:
        ready, _, _ = select.select([fd], [], [], max(0.0, deadline - time.monotonic()))
        if not ready:
            continue
        try:
            chunk = os.read(fd, 256)
        except BlockingIOError:
            continue
        if not chunk:
            continue
        buf.extend(chunk)
        # 收够"站号+功能码+字节数"后按字节数判断整帧到齐
        if len(buf) >= 3 and buf[1] in (0x03, 0x04):
            if buf[1] == 0x03 and len(buf) >= 3 + buf[2] + 2:
                break
    return bytes(buf)


def hx(data):
    return " ".join(f"{b:02X}" for b in data) if data else "(空)"


def self_test():
    """不碰硬件，校验 CRC 与帧构造/解析逻辑。"""
    cases = [
        ((0x01, 0x03, 0x00, 0x00, 0x00, 0x01), "01 03 00 00 00 01 84 0A"),
        ((0x01, 0x03, 0x00, 0x00, 0x00, 0x02), "01 03 00 00 00 02 C4 0B"),
        ((0x01, 0x02, 0x00, 0x00, 0x00, 0x04), "01 02 00 00 00 04 79 C9"),
        ((0x01, 0x05, 0x00, 0x00, 0xFF, 0x00), "01 05 00 00 FF 00 8C 3A"),
    ]
    ok = True
    for payload, expected in cases:
        got = hx(with_crc(payload))
        status = "OK " if got == expected else "FAIL"
        ok &= got == expected
        print(f"[{status}] {' '.join(f'{b:02X}' for b in payload)} -> {got}")
    # 已知正常响应
    good = bytes.fromhex("01 03 02 00 01 79 84")
    print(f"[{'OK ' if check_crc(good) else 'FAIL'}] 响应 CRC 校验 {hx(good)}")
    ok &= check_crc(good)
    # 篡改一位后必须被拒
    bad = bytearray(good)
    bad[4] ^= 0x01
    rejected = not check_crc(bytes(bad))
    print(f"[{'OK ' if rejected else 'FAIL'}] 篡改响应被拒 {hx(bytes(bad))}")
    ok &= rejected
    print("SELF TEST PASS" if ok else "SELF TEST FAIL")
    return 0 if ok else 1


def main():
    ap = argparse.ArgumentParser(description="STM32-ModbusLab FC03 真机探测")
    ap.add_argument("--port", help="串口设备，如 /dev/ttyUSB0")
    ap.add_argument("--slave", type=lambda s: int(s, 0), default=SLAVE_DEFAULT, help="从站地址，默认 1")
    ap.add_argument("--addr", type=lambda s: int(s, 0), default=0, help="起始寄存器，默认 0（HR0）")
    ap.add_argument("--count", type=lambda s: int(s, 0), default=1, help="寄存器数量，默认 1")
    ap.add_argument("--timeout", type=float, default=0.15, help="读超时秒，默认 0.15")
    ap.add_argument("--expect", help="期望的寄存器值列表，逗号分隔，如 1 或 1,10")
    ap.add_argument("--list-ports", action="store_true", help="列出可见串口后退出")
    ap.add_argument("--self-test", action="store_true", help="只做 CRC/帧逻辑自检，不碰硬件")
    ap.add_argument("--dry-run", action="store_true", help="只打印将发送的帧，不打开串口")
    args = ap.parse_args()

    if args.self_test:
        return self_test()

    if args.list_ports:
        ports = found_ports()
        print("可用串口：" + (", ".join(ports) if ports else "（无 /dev/ttyUSB* /dev/ttyACM* /dev/serial/by-id/*）"))
        return 0 if ports else 2

    request = build_fc03(args.slave, args.addr, args.count)
    expected_resp = None
    if args.expect:
        vals = [int(v, 0) for v in args.expect.split(",")]
        if len(vals) != args.count:
            print(f"参数错误：--expect 给了 {len(vals)} 个值，但 --count={args.count}")
            return 1
        payload = [args.slave, 0x03, 2 * args.count]
        for v in vals:
            payload.extend((v >> 8, v & 0xFF))
        expected_resp = with_crc(payload)

    print(f"请求: {hx(request)}   (slave={args.slave} addr={args.addr} count={args.count})")
    if expected_resp:
        print(f"预期响应: {hx(expected_resp)}")

    if args.dry_run:
        print("DRY-RUN: 未打开串口，未产生任何总线流量 → NOT TESTED")
        return 0

    if not args.port:
        ports = found_ports()
        print("BLOCKED: 未指定 --port" + (f"，当前可见串口 {ports}" if ports else "，且系统中无 USB-RS485/串口适配器"))
        return 2
    if not os.path.exists(args.port):
        print(f"BLOCKED: 端口不存在 {args.port}")
        return 2

    fd = open_8e1(args.port, args.timeout)
    try:
        resp = transact(fd, request, args.timeout)
    finally:
        os.close(fd)

    if not resp:
        print(f"NOT TESTED: {args.timeout}s 内无响应（检查接线/供电/波特率/站号）")
        return 3

    print(f"响应: {hx(resp)}")
    if not check_crc(resp):
        print("FAIL: CRC 校验不通过")
        return 4
    if resp[0] != args.slave or resp[1] != 0x03:
        print(f"FAIL: 站号/功能码不符（got slave={resp[0]} func=0x{resp[1]:02X}）")
        return 4
    if len(resp) != 5 + 2 * args.count or resp[2] != 2 * args.count:
        print(f"FAIL: 长度/字节数不符（len={len(resp)} bc={resp[2]}）")
        return 4
    if expected_resp and resp != expected_resp:
        print("FAIL: 数据与 --expect 不一致")
        return 4

    regs = [(resp[3 + 2 * i] << 8) | resp[4 + 2 * i] for i in range(args.count)]
    print(f"寄存器值: {regs}")
    print("BUS PASS: FC03 响应 CRC/站号/功能码/字节数校验通过")
    return 0


if __name__ == "__main__":
    sys.exit(main())
