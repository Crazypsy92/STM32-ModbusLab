#!/usr/bin/env python3
"""Re-check the archived V1.0-RC results from the raw SWD logs (stdlib only).

Usage (from the repository root):
  python3 tools/hw/v10rc_audit.py | tee docs/hw_verify/v1_0_rc/raw/result_audit.log

The script never touches a target. It parses the archived OpenOCD symbol
dumps and asserts the pass criteria quoted in docs/hw_verify/v1_0_rc/.
"""

import csv
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
RAW = ROOT / "docs" / "hw_verify" / "v1_0_rc" / "raw"

failures = 0


def check(name, got, want):
    global failures
    ok = got == want
    if not ok:
        failures += 1
    print(f"{name:28s} got=0x{got:08X} ({got}) want={want} "
          f"{'PASS' if ok else 'FAIL'}")


def symbols(path):
    lines = path.read_text().splitlines()
    out = {}
    i = 0
    while i < len(lines):
        m = re.match(r"SYMBOL (\S+) 0x([0-9A-Fa-f]+) (\d+)", lines[i])
        if m and i + 1 < len(lines):
            vals = re.findall(r"\b([0-9a-fA-F]{8})\b", lines[i + 1])
            if vals:
                out[m.group(1)] = int(vals[0], 16)
            i += 2
        else:
            i += 1
    return out


def words_after(path, symbol, count):
    out = []
    started = False
    for line in path.read_text().splitlines():
        if line.startswith(f"SYMBOL {symbol} "):
            started = True
            continue
        if started and line.startswith("SYMBOL "):
            break
        if started and line.startswith("0x"):
            out += [int(x, 16)
                    for x in re.findall(r"\b[0-9a-fA-F]{8}\b", line)]
    return out[:count]


def main():
    global failures
    p6 = symbols(RAW / "swd_master_p6.log")
    for name, want in {
        "g_mb6_done": 1,
        "g_mb6_busy_ex_ok": 1,
        "g_mb6_busy_ex_code": 6,
        "g_mb6_unit_rollback_ok": 1,
        "g_mb6_unit_rollback_ms": 6805,
        "g_mb6_unit_rollback_timeouts": 40,
        "g_mb6_unit_confirm_ok": 1,
        "g_mb6_unit_confirm_polls": 10,
        "g_mb6_unit_reset_ok": 1,
        "g_mb6_unit_reset_ms": 1876,
        "g_mb6_unit_after_reset": 2,
        "g_mb6_unit_rst_cause": 0x09,
        "g_mb6_unit_factory_ok": 1,
        "g_mb6_p19200_frames": 1200,
        "g_mb6_p19200_fail": 0,
        "g_mb6_p19200_timeouts": 0,
        "g_mb6_p19200_crc": 0,
        "g_mb6_p19200_uart_errors": 0,
        "g_mb6_p19200_t15_violations": 0,
        "g_mb6_p19200_brr": 0x753,
        "g_mb6_p19200_arr": 0x7D5,
        "g_mb6_p19200_t15_us": 860,
        "g_mb6_p19200_t35_us": 2006,
        "g_mb6_p19200_ok": 1,
        "g_mb6_p19200_restore_ok": 1,
        "g_mb6_steady_ms": 180004,
        "g_mb6_steady_frames": 25715,
        "g_mb6_steady_timeouts": 0,
        "g_mb6_steady_crc": 0,
        "g_mb6_fc08_mismatch": 0,
        "g_mb6_e3_rollback_ms": 7146,
        "g_mb6_iwdg_reset_ms": 1994,
    }.items():
        check("P6 " + name, p6[name], want)

    snap = words_after(RAW / "swd_final_snapshot_p6.log",
                       "g_mb6_final_snapshot", 7)
    check("P6 final snapshot frames", snap[0], 26936)
    check("P6 final snapshot requests", snap[3], 26936)

    sw = words_after(RAW / "swd_slave_stats_p6.log", "g_mb_stats", 66)
    check("slave cfg_loaded", sw[204 // 4], 1)
    check("slave rst_iwdg", sw[232 // 4], 1)
    check("slave frames_rx", sw[0], 26936)
    check("slave requests", sw[1], 26936)

    s5 = symbols(RAW / "swd_master_s5.log")
    for name, want in {
        "g_mb5_done": 1,
        "g_mb5_back_ratio_permille": 990,
        "g_mb5_recover_ms": 3056,
        "g_mb5_write_bypass": 20,
        "g_mb5_write_lat_max_ms": 56,
        "g_mb5_crc_rejects": 5,
        "g_mb5_queue_left": 0,
    }.items():
        check("S5 " + name, s5[name], want)
    node_fail = words_after(RAW / "swd_master_s5.log", "g_mb5_node_fail", 5)
    check("S5 node1_fail", node_fail[1], 0)
    check("S5 node2_fail", node_fail[2], 0)

    hr1 = []
    for line in (RAW / "swd_router_hr1_s5.log").read_text().splitlines():
        m = re.match(r"^0x[0-9a-f]+: ([0-9a-fA-F]{8})", line)
        if m:
            hr1.append(int(m.group(1), 16) & 0xFFFF)
    for i, value in enumerate(hr1, 1):
        check(f"S5 broadcast node{i} HR1", value, 42)

    for name, cols in (("unit_change.csv", 10), ("baud_19200.csv", 14),
                       ("stage5_regress.csv", 5), ("resources.csv", 9),
                       ("summary.csv", 4)):
        rows = list(csv.reader((ROOT / "docs" / "hw_verify" / "v1_0_rc" /
                                name).open()))
        widths = {len(r) for r in rows}
        ok = widths == {cols}
        if not ok:
            failures += 1
        print(f"CSV {name:24s} rows={len(rows)} widths={sorted(widths)} "
              f"{'PASS' if ok else 'FAIL'}")

    print("AUDIT", "PASS" if failures == 0 else f"FAIL ({failures})")
    return 0 if failures == 0 else 1


if __name__ == "__main__":
    raise SystemExit(main())
