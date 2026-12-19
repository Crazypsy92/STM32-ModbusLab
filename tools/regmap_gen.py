#!/usr/bin/env python3
"""Single-source Modbus register map generator (standard library only).

`tools/regmap.json` is the source of truth. This tool renders

  * BSP/Inc/modbus_regmap_gen.h  -- address/range macros, generated static
    assertions against modbus.h, and an optional table for the host suite;
  * docs/protocol_regmap.md      -- the customer / HMI-facing protocol table;

and, with --check, verifies that the JSON, modbus.h and both generated files
are still byte-for-byte consistent with each other.

Usage:
  python3 tools/regmap_gen.py
  python3 tools/regmap_gen.py --check
"""

import argparse
import json
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
JSON_PATH = ROOT / "tools" / "regmap.json"
HEADER_PATH = ROOT / "BSP" / "Inc" / "modbus_regmap_gen.h"
DOC_PATH = ROOT / "docs" / "protocol_regmap.md"
MODBUS_H = ROOT / "BSP" / "Inc" / "modbus.h"

ACCESS_CODE = {"RO": 0, "RW": 1, "WO": 2, "NA": 3}
ACCESS_TEXT = {"RO": "RO", "RW": "RW", "WO": "WO", "NA": "—"}

DEFINE_RE = re.compile(
    r"^#define\s+(MB_[A-Z0-9_]+)\s+\(?\s*(0x[0-9A-Fa-f]+|[0-9]+)[uUlL]*\s*\)?"
    r"\s*(?:/\*.*\*/)?\s*$",
    re.MULTILINE)

# Value macros that happen to be <= 0x1F but are not addresses.
EXCLUDE_SUFFIXES = (
    "_DEFAULT", "_MAGIC", "_MIN", "_MAX", "_CODE", "_VERSION",
    "_SET", "_CLEAR", "_HANG", "_WORDS",
)


class RegmapError(Exception):
    pass


def load_json():
    try:
        return json.loads(JSON_PATH.read_text(encoding="utf-8"))
    except FileNotFoundError:
        raise RegmapError(f"missing {JSON_PATH.relative_to(ROOT)}")
    except json.JSONDecodeError as exc:
        raise RegmapError(f"invalid JSON: {exc}")


def parse_defines(text):
    out = {}
    for match in DEFINE_RE.finditer(text):
        name, value = match.group(1), match.group(2)
        out[name] = int(value, 0)
    return out


def is_address_macro(name, value):
    return (name.startswith("MB_HR_") and value <= 0x1F and
            not name.endswith(EXCLUDE_SUFFIXES))


def partition_entries(data, name):
    part = data[name]
    entries = part["entries"]
    count = part["count"]
    seen = set()
    for entry in entries:
        addr = entry["addr"]
        if addr in seen:
            raise RegmapError(f"{name}: duplicate address {addr}")
        seen.add(addr)
        if not (0 <= addr < count):
            raise RegmapError(f"{name}: address {addr} outside 0..{count - 1}")
        access = entry["access"]
        if access not in ACCESS_CODE:
            raise RegmapError(f"{name}: bad access {access!r} at {addr}")
        if access in ("RW", "WO"):
            lo = entry.get("min", 0)
            hi = entry.get("max", 0)
            if lo > hi:
                raise RegmapError(f"{name}: min > max at {addr}")
            if access == "RW":
                default = entry.get("default", lo)
                if not (lo <= default <= hi):
                    raise RegmapError(
                        f"{name}: default outside range at {addr}")
    if len(seen) != count:
        raise RegmapError(
            f"{name}: {len(seen)} entries do not cover {count} addresses")
    return entries


def validate(data):
    if data.get("version", "") == "":
        raise RegmapError("version is empty")
    for part in ("coils", "discrete_inputs", "input_registers",
                 "holding_registers"):
        partition_entries(data, part)
    expected_counts = {
        "MB_COIL_COUNT": data["coils"]["count"],
        "MB_DI_COUNT": data["discrete_inputs"]["count"],
        "MB_INPUT_COUNT": data["input_registers"]["count"],
        "MB_HOLDING_COUNT": data["holding_registers"]["count"],
    }
    defines = parse_defines(MODBUS_H.read_text(encoding="utf-8"))
    for macro, value in expected_counts.items():
        if defines.get(macro) != value:
            raise RegmapError(
                f"modbus.h {macro}={defines.get(macro)} != JSON {value}")

    expected = {}
    for entry in data["holding_registers"]["entries"]:
        macro = entry.get("macro")
        if macro:
            expected[macro] = entry["addr"]
    for item in data["holding_registers"]["range_macros"]:
        macro = item["macro"]
        if macro in expected:
            raise RegmapError(f"duplicate holding macro {macro}")
        expected[macro] = item["value"]

    actual = {name: value for name, value in defines.items()
              if is_address_macro(name, value)}
    for macro, value in expected.items():
        if actual.get(macro) != value:
            raise RegmapError(
                f"modbus.h {macro}={actual.get(macro)} != JSON {value}")
    for macro, value in actual.items():
        if macro not in expected:
            raise RegmapError(
                f"modbus.h {macro}={value} is missing from tools/regmap.json")

    if defines.get("MB_HR_FW_VERSION") != data["fw_version"]:
        raise RegmapError("MB_HR_FW_VERSION does not match JSON fw_version")
    if defines.get("MB_HR_CFG_UNIT_DEFAULT") != data["default_unit"]:
        raise RegmapError("MB_HR_CFG_UNIT_DEFAULT does not match JSON")
    if defines.get("MB_HR_CFG_BAUD_DEFAULT") != data["default_baud"]:
        raise RegmapError("MB_HR_CFG_BAUD_DEFAULT does not match JSON")
    return defines


def holding_macro(entry_macro):
    return "MB_RMAP_" + entry_macro[len("MB_"):]


def flat_entries(data):
    """(kind, entry, generated macro or None) in table order."""
    out = []
    for entry in data["coils"]["entries"]:
        out.append(("coil", entry, "MB_RMAP_CO_" + entry["name"]))
    for entry in data["discrete_inputs"]["entries"]:
        out.append(("di", entry, "MB_RMAP_DI_" + entry["name"]))
    for entry in data["input_registers"]["entries"]:
        out.append(("ir", entry, "MB_RMAP_IR_" + entry["name"]))
    for entry in data["holding_registers"]["entries"]:
        macro = holding_macro(entry["macro"]) if entry.get("macro") else None
        out.append(("hr", entry, macro))
    return out


def timing_rows(data):
    rows = []
    for baud in data["timing_bauds"]:
        char_us = (11 * 1000000 + baud - 1) // baud
        if baud > 19200:
            t15 = 750 + char_us
            t35 = 1750 + char_us
            rule = "固定 750/1750 µs + 1 字符接收保护"
        else:
            t15 = (15 * char_us + 9) // 10
            t35 = (35 * char_us + 9) // 10
            rule = "1.5/3.5 字符时间"
        brr = (36000000 + baud // 2) // baud
        rows.append((baud, brr, char_us, t15, t35, rule))
    return rows


def add_macro(add, name, value):
    """Emit one #define together with the Doxygen brief the shipped header carries."""
    add(f"/** @brief {name}. */")
    add(f"#define {name} {value}")


def add_static_assert(add, expr, message):
    """Emit one _Static_assert, wrapped exactly like clang-format (ColumnLimit 100)."""
    line = f'_Static_assert({expr}, "{message}");'
    if len(line) <= 100:
        add(line)
        return
    add(f"_Static_assert({expr},")
    add(f'{" " * len("_Static_assert(")}"{message}");')


def render_header(data):
    lines = []
    add = lines.append
    add("/**")
    add(" * @file modbus_regmap_gen.h")
    add(" * @brief AUTO-GENERATED from tools/regmap.json. Do not edit by hand.")
    add(" *")
    add(" * Regenerate with: python3 tools/regmap_gen.py")
    add(" * Verify with:     python3 tools/regmap_gen.py --check")
    add(" */")
    add("#ifndef MODBUS_REGMAP_GEN_H")
    add("#define MODBUS_REGMAP_GEN_H")
    add("")
    add_macro(add, "MB_RMAP_VERSION", f'"{data["version"]}"')
    add_macro(add, "MB_RMAP_DEFAULT_UNIT", f'{data["default_unit"]}u')
    add_macro(add, "MB_RMAP_DEFAULT_BAUD", f'{data["default_baud"]}u')
    add_macro(add, "MB_RMAP_FW_VERSION", f'0x{data["fw_version"]:04X}u')
    add("")
    add_macro(add, "MB_RMAP_COIL_COUNT", f'{data["coils"]["count"]}u')
    add_macro(add, "MB_RMAP_DI_COUNT", f'{data["discrete_inputs"]["count"]}u')
    add_macro(add, "MB_RMAP_INPUT_COUNT", f'{data["input_registers"]["count"]}u')
    add_macro(add, "MB_RMAP_HOLDING_COUNT", f'{data["holding_registers"]["count"]}u')
    add("")
    add("/* Holding-register addresses and range boundaries. */")
    for entry in data["holding_registers"]["entries"]:
        if entry.get("macro"):
            add_macro(add, holding_macro(entry["macro"]), f'0x{entry["addr"]:04X}u')
    for item in data["holding_registers"]["range_macros"]:
        add_macro(add, holding_macro(item["macro"]), f'0x{item["value"]:04X}u')
    add("")
    for kind, prefix in (("coils", "CO"), ("discrete_inputs", "DI"),
                         ("input_registers", "IR")):
        add(f"/* {kind.replace('_', ' ')}. */")
        for entry in data[kind]["entries"]:
            add_macro(add, f'MB_RMAP_{prefix}_{entry["name"]}',
                      f'0x{entry["addr"]:04X}u')
        add("")

    add("#ifdef MB_REGMAP_CHECK")
    add('#include "modbus.h"')
    add("")
    add("/* The generated map must match the shipped protocol core exactly. */")
    for entry in data["holding_registers"]["entries"]:
        if entry.get("macro"):
            macro = entry["macro"]
            add_static_assert(add, f"{holding_macro(macro)} == {macro}",
                              f"regmap mismatch: {macro}")
    for item in data["holding_registers"]["range_macros"]:
        macro = item["macro"]
        add_static_assert(add, f"{holding_macro(macro)} == {macro}",
                          f"regmap mismatch: {macro}")
    add_static_assert(add, "MB_RMAP_FW_VERSION == MB_HR_FW_VERSION",
                      "regmap mismatch: MB_HR_FW_VERSION")
    add_static_assert(add, "MB_RMAP_DEFAULT_UNIT == MB_HR_CFG_UNIT_DEFAULT",
                      "regmap mismatch: MB_HR_CFG_UNIT_DEFAULT")
    add_static_assert(add, "MB_RMAP_DEFAULT_BAUD == MB_HR_CFG_BAUD_DEFAULT",
                      "regmap mismatch: MB_HR_CFG_BAUD_DEFAULT")
    add_static_assert(add, "MB_RMAP_COIL_COUNT == MB_COIL_COUNT",
                      "regmap mismatch: MB_COIL_COUNT")
    add_static_assert(add, "MB_RMAP_DI_COUNT == MB_DI_COUNT",
                      "regmap mismatch: MB_DI_COUNT")
    add_static_assert(add, "MB_RMAP_INPUT_COUNT == MB_INPUT_COUNT",
                      "regmap mismatch: MB_INPUT_COUNT")
    add_static_assert(add, "MB_RMAP_HOLDING_COUNT == MB_HOLDING_COUNT",
                      "regmap mismatch: MB_HOLDING_COUNT")
    add("#endif /* MB_REGMAP_CHECK */")
    add("")

    add("#ifdef MB_REGMAP_EMIT_TABLE")
    add("typedef enum {")
    add("    MB_RMAP_KIND_COIL = 0,")
    add("    MB_RMAP_KIND_DI = 1,")
    add("    MB_RMAP_KIND_IR = 2,")
    add("    MB_RMAP_KIND_HR = 3")
    add("} MbRegmapKind;")
    add("")
    add("typedef enum {")
    add("    MB_RMAP_ACCESS_RO = 0,")
    add("    MB_RMAP_ACCESS_RW = 1,")
    add("    MB_RMAP_ACCESS_WO = 2,")
    add("    MB_RMAP_ACCESS_NA = 3")
    add("} MbRegmapAccess;")
    add("")
    add("typedef struct {")
    add("    uint16_t addr;")
    add("    uint8_t kind;")
    add("    uint8_t access;")
    add("    uint16_t min;")
    add("    uint16_t max;")
    add("    const char *name;")
    add("} MbRegmapEntry;")
    add("")
    add("static const MbRegmapEntry g_mb_regmap[] = {")
    for kind, entry, _macro in flat_entries(data):
        access = entry["access"]
        lo = entry.get("min", 0)
        hi = entry.get("max", 0)
        add(f'    {{0x{entry["addr"]:04X}u, MB_RMAP_KIND_{kind.upper()}, '
            f'MB_RMAP_ACCESS_{access}, {lo}u, {hi}u, "{entry["name"]}"}},')
    add("};")
    add("")
    add("#define MB_RMAP_ENTRY_COUNT "
        "(sizeof(g_mb_regmap) / sizeof(g_mb_regmap[0]))")
    add("#endif /* MB_REGMAP_EMIT_TABLE */")
    add("")
    add("#endif /* MODBUS_REGMAP_GEN_H */")
    return "\n".join(lines) + "\n"


def access_range(entry):
    access = entry["access"]
    if access == "NA":
        return "—"
    if access == "RO":
        if "min" in entry and "max" in entry:
            return f"{entry['min']}..{entry['max']}"
        return "只读"
    if access == "WO":
        if entry["min"] == entry["max"]:
            return f"仅写 0x{entry['min']:04X}"
        return f"枚举 0x{entry['min']:04X}..0x{entry['max']:04X}"
    lo, hi = entry.get("min", 0), entry.get("max", 0)
    default = entry.get("default", lo)
    return f"{lo}..{hi}（默认 {default}）"


def render_doc(data):
    lines = []
    add = lines.append
    add(f"# STM32-ModbusLab 从站协议点表（{data['version']}）")
    add("")
    add("> 本文件由 `tools/regmap_gen.py` 从 `tools/regmap.json` 生成，"
        "请勿手工编辑。")
    add("> 修改点表时改 JSON，然后执行 `python3 tools/regmap_gen.py`；"
        "一致性检查用 `python3 tools/regmap_gen.py --check`。")
    add("")
    add("## 1. 通信参数")
    add("")
    add("| 项目 | 值 |")
    add("|---|---|")
    add("| 物理层 | RS485，两线差分，自动流向收发器 |")
    add("| 串口 | USART2，`PA2=TX` / `PA3=RX` |")
    add(f"| 默认站号 | {data['default_unit']}（1..247 可在线修改） |")
    add(f"| 默认波特率 | {data['default_baud']} 8E1（8 数据位、偶校验、1 停止位） |")
    add("| 帧格式 | Modbus RTU，CRC-16/MODBUS，低字节先发 |")
    add("| 单帧长度 | 4..256 字节 |")
    add(f"| 固件版本寄存器 | HR0x000C = 0x{data['fw_version']:04X} |")
    add("")
    add("## 2. 功能码")
    add("")
    add("| 功能码 | 名称 | 支持范围 |")
    add("|---|---|---|")
    add("| 0x01 | Read Coils | 0x0000..0x0007 |")
    add("| 0x02 | Read Discrete Inputs | 0x0000..0x0003 |")
    add("| 0x03 | Read Holding Registers | 0x0000..0x001F（见分区） |")
    add("| 0x04 | Read Input Registers | 0x0000..0x0007 |")
    add("| 0x05 | Write Single Coil | 0x0000..0x0007 |")
    add("| 0x06 | Write Single Register | 参数区与安全改参区 |")
    add("| 0x0F | Write Multiple Coils | 0x0000..0x0007 |")
    add("| 0x10 | Write Multiple Registers | 仅参数区 0x0000..0x0005 |")
    add("| 0x08 | Diagnostics | 0x0000/0x000A..0x000F，厂商 0x00F0 快照 |")
    add("")

    for title, part in (("3. 线圈（FC01/05/0F）", "coils"),
                        ("4. 离散输入（FC02）", "discrete_inputs"),
                        ("5. 输入寄存器（FC04）", "input_registers")):
        prefix = {"coils": "CO", "discrete_inputs": "DI",
                  "input_registers": "IR"}[part]
        add(f"## {title}")
        add("")
        add("| 地址 | 宏 | 权限 | 说明 |")
        add("|---:|---|---|---|")
        for entry in data[part]["entries"]:
            add(f'| 0x{entry["addr"]:04X} | `MB_RMAP_{prefix}_{entry["name"]}` | '
                f'{ACCESS_TEXT[entry["access"]]} | {entry["desc"]} |')
        add("")

    add("## 6. 保持寄存器（FC03/06/10）")
    add("")
    add("| 地址 | 宏 | 权限 | 范围/默认 | 说明 |")
    add("|---:|---|---|---|---|")
    for entry in data["holding_registers"]["entries"]:
        macro = entry.get("macro", "")
        macro_text = f"`{macro}`" if macro else "—"
        add(f'| 0x{entry["addr"]:04X} | {macro_text} | '
            f'{ACCESS_TEXT[entry["access"]]} | {access_range(entry)} | '
            f'{entry["desc"]} |')
    add("")
    add("### 6.1 分区边界宏")
    add("")
    add("| 宏 | 值 | 说明 |")
    add("|---|---:|---|")
    for item in data["holding_registers"]["range_macros"]:
        add(f'| `{item["macro"]}` | 0x{item["value"]:04X} | {item["desc"]} |')
    add("")

    add("## 7. 异常码")
    add("")
    add("| 码 | 名称 | 触发条件 |")
    add("|---|---|---|")
    add("| 0x01 | Illegal Function | 不支持的 FC 或 FC08 子功能 |")
    add("| 0x02 | Illegal Data Address | 只读区写、空洞、未映射区、跨区访问、"
        "广播改参 |")
    add("| 0x03 | Illegal Data Value | 参数超出范围、坏魔数、非法波特率/站号 |")
    add("| 0x04 | Slave Device Failure | 测试命令置位的锁存故障（仅清除命令放行） |")
    add("| 0x06 | Slave Device Busy | 改参 PENDING/TRIAL 窗口内再次请求改站号/"
        "波特率/恢复出厂 |")
    add("")

    add("## 8. 安全改参流程")
    add("")
    add("1. 主站用 FC06 写 HR0x0018（波特率代码 `baud/100`）或 HR0x0019（站号）"
        "或 HR0x001B（恢复出厂魔数 0x5AFE）。")
    add("2. 从站先正常回显 FC06，然后等回复帧发送完成、UART 空闲后切换到新参数，"
        "并开启 7000 ms 试用窗（HR0x001C=1）。")
    add("3. 试用窗内且在新参数下写 HR0x001A=0xA5C3 确认；从站进入 COMMITTED 并把"
        "配置写入末页 Flash。")
    add("4. 试用窗内未确认则自动回滚到旧参数；HR0x001D 回滚计数加 1。")
    add("5. 窗口内再次请求改参（HR0x0018/0019/001B）直接返回异常 06，不会覆盖"
        "当前目标。确认命令 HR0x001A 不受 06 拦截。")
    add("6. 复位/掉电后从站从末页配置启动；HR0x001F 给出本次复位原因映射。")
    add("")

    add("## 9. 波特率与帧定时")
    add("")
    add("8E1 每字符 11 bit。`≤19200` 按 1.5/3.5 字符时间计算；`>19200` 使用"
        "规范固定值 750/1750 µs 并加 1 个字符的接收保护。19200 是分界点，"
        "仍走 1.5/3.5 字符分支。")
    add("")
    add("| 波特率 | BRR（36 MHz APB1） | 字符时间 | T1.5 | T3.5 | 规则 |")
    add("|---:|---:|---:|---:|---:|---|")
    for baud, brr, char_us, t15, t35, rule in timing_rows(data):
        add(f"| {baud} | 0x{brr:03X}（{brr}） | {char_us} µs | {t15} µs | "
            f"{t35} µs | {rule} |")
    add("")
    add("> 定时值是固件按上述公式计算并写入 USART2->BRR / TIM3->ARR 的参数，"
        "不是示波器边沿测量值。")
    add("")
    return "\n".join(lines) + "\n"


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--check", action="store_true",
                    help="verify JSON/modbus.h/generated files agree")
    args = ap.parse_args(argv)

    try:
        data = load_json()
        validate(data)
        header = render_header(data)
        doc = render_doc(data)
    except RegmapError as exc:
        print(f"REGMAP ERROR: {exc}", file=sys.stderr)
        return 1

    if args.check:
        ok = True
        for path, expected in ((HEADER_PATH, header), (DOC_PATH, doc)):
            try:
                actual = path.read_text(encoding="utf-8")
            except FileNotFoundError:
                print(f"REGMAP ERROR: missing {path.relative_to(ROOT)}",
                      file=sys.stderr)
                ok = False
                continue
            if actual != expected:
                print(f"REGMAP ERROR: {path.relative_to(ROOT)} is stale "
                      f"(run python3 tools/regmap_gen.py)", file=sys.stderr)
                ok = False
        if ok:
            print("REGMAP CHECK PASS")
            return 0
        return 1

    HEADER_PATH.write_text(header, encoding="utf-8")
    DOC_PATH.write_text(doc, encoding="utf-8")
    print(f"wrote {HEADER_PATH.relative_to(ROOT)}")
    print(f"wrote {DOC_PATH.relative_to(ROOT)}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
