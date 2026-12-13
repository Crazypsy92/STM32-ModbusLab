#!/usr/bin/env python3
"""Dump Stage 6 SWD-visible globals from one ST-LINK board.

Example:
  python3 tools/hw/stage6_dump.py --location 1-3.3 \
      --elf build/p6_master/STM32-ModbusLab.elf \
      --symbol g_mb_stats --symbol g_mb6_phase --resume

The helper resolves symbol addresses/sizes with arm-none-eabi-nm, halts the
core, reads the words with OpenOCD's mdw, and (optionally) resumes. It never
writes target memory. Word values are printed in address order so the raw
output can be archived next to docs/hw_verify/stage6/README.md.
"""
import argparse
import re
import subprocess
import sys


def symbols(elf):
    out = subprocess.check_output(
        ["arm-none-eabi-nm", "-S", elf], text=True, errors="replace")
    table = {}
    for line in out.splitlines():
        parts = line.split()
        if len(parts) >= 4:
            try:
                addr = int(parts[0], 16)
                size = int(parts[1], 16)
            except ValueError:
                continue
            name = parts[3]
            if size:
                table[name] = (addr, size)
        elif len(parts) == 3:
            try:
                addr = int(parts[0], 16)
            except ValueError:
                continue
            table[parts[2]] = (addr, 4)
    return table


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--location", required=True,
                    help="OpenOCD adapter usb location, e.g. 1-3.3")
    ap.add_argument("--elf", required=True)
    ap.add_argument("--symbol", action="append", required=True)
    ap.add_argument("--resume", action="store_true")
    ap.add_argument("--openocd", default="openocd")
    args = ap.parse_args()

    table = symbols(args.elf)
    cmds = ["init", "halt"]
    for name in args.symbol:
        if name not in table:
            print(f"missing symbol: {name}", file=sys.stderr)
            return 1
        addr, size = table[name]
        words = max(1, (size + 3) // 4)
        cmds.append(f'echo "SYMBOL {name} 0x{addr:08X} {size}"')
        cmds.append(f"mdw 0x{addr:08X} {words}")
    if args.resume:
        cmds.append("resume")
    cmds.append("shutdown")

    cmd = [args.openocd, "-f", "interface/stlink.cfg",
           "-f", "target/stm32f1x.cfg",
           "-c", f"adapter usb location {args.location}"]
    for c in cmds:
        cmd += ["-c", c]
    proc = subprocess.run(cmd, text=True, stdout=subprocess.PIPE,
                          stderr=subprocess.STDOUT)
    for line in proc.stdout.splitlines():
        if line.startswith("SYMBOL ") or re.match(r"^0x[0-9a-fA-F]+:", line):
            print(line)
    return proc.returncode


if __name__ == "__main__":
    raise SystemExit(main())
