#!/usr/bin/env python3
"""data/pids.csv -> src/data/b48_pid_data.h и копии для админки. Запуск: python3 tools/gen_pids.py"""
import csv
import re
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
CSV_PATH = ROOT / "data" / "pids.csv"
HEADER_PATH = ROOT / "src" / "data" / "b48_pid_data.h"
FACTORY_PATH = ROOT / "src" / "data" / "factory_settings.h"
# Vercel видит только папку admin/, поэтому каталог и заводские настройки копируются туда
ADMIN_CSV_PATH = ROOT / "admin" / "api" / "pids.csv"
ADMIN_FACTORY_PATH = ROOT / "admin" / "api" / "factory.json"

COLUMNS = "pid description units data_type multiply divide add label decimals".split()
DATA_TYPES = {"BITFIELD", "unsigned char", "signed char", "unsigned int",
              "signed int", "unsigned long", "signed long"}
# Числа копируются в C++ как есть: "010" там восьмеричное, "nan" и "1_000" не соберутся
NUMBER = re.compile(r"-?(0|[1-9][0-9]*)(\.[0-9]+)?([eE][-+]?[0-9]{1,2})?")

TEMPLATE = """// Сгенерировано из data/pids.csv: правьте CSV и запустите tools/gen_pids.py
#ifndef B48_PID_DATA_H
#define B48_PID_DATA_H

#include <stddef.h>
#include "obd/bmw_pid_entry.h"

static const bmw_pid_entry b48_pid_data_data[] = {
%s
};

#define B48_PID_DATA_DATA_COUNT (sizeof(b48_pid_data_data) / sizeof(b48_pid_data_data[0]))

#endif // B48_PID_DATA_H
"""


def c_string(text):
    if any(ch < " " for ch in text):
        raise ValueError(f"control character in {text!r}")
    return '"' + text.replace("\\", "\\\\").replace('"', '\\"') + '"'


def c_row(row):
    """Проверяет строку CSV и возвращает (номер PID, строка C). Числа переносятся как написаны."""
    if None in row or None in row.values():
        raise ValueError("wrong number of columns")
    if not re.fullmatch(r"[0-9A-Fa-f]{4}", row["pid"]):
        raise ValueError("pid must be 4 hex digits")
    pid = int(row["pid"], 16)
    if pid == 0:
        raise ValueError("pid 0000 means empty")
    if row["data_type"] not in DATA_TYPES:
        raise ValueError(f"unknown data_type {row['data_type']!r}")
    for name in ("multiply", "divide", "add"):
        if not NUMBER.fullmatch(row[name]):
            raise ValueError(f"{name}: not a plain number: {row[name]!r}")
    if float(row["divide"]) == 0:
        raise ValueError("divide must not be 0")
    if not re.fullmatch(r"[0-6]", row["decimals"]):
        raise ValueError("decimals must be 0..6")
    fields = [f"0x{pid:04X}", c_string(row["description"]), c_string(row["units"]),
              c_string(row["data_type"]), row["multiply"], row["divide"], row["add"],
              c_string(row["label"]), row["decimals"]]
    return pid, "    {" + ", ".join(fields) + "},"


def render(lines):
    reader = csv.DictReader(lines)
    if reader.fieldnames != COLUMNS:
        raise ValueError(f"columns must be: {','.join(COLUMNS)}")
    rows = {}
    for row in reader:
        try:
            pid, text = c_row(row)
            if pid in rows:
                raise ValueError("duplicate pid")
        except ValueError as error:
            raise ValueError(f"pids.csv line {reader.line_num}: {error}") from None
        rows[pid] = text
    if not rows:
        raise ValueError("pids.csv has no rows")
    # прошивка ищет PID двоичным поиском: порядок по возрастанию
    return TEMPLATE % "\n".join(rows[pid] for pid in sorted(rows))


def factory_json(header):
    return header.split('R"json(', 1)[1].split(')json"', 1)[0] + "\n"


def main():
    with CSV_PATH.open(encoding="utf-8-sig", newline="") as source:  # -sig: Excel добавляет BOM
        header = render(source)
    HEADER_PATH.write_text(header, encoding="utf-8", newline="\n")
    ADMIN_CSV_PATH.write_bytes(CSV_PATH.read_bytes())
    ADMIN_FACTORY_PATH.write_text(factory_json(FACTORY_PATH.read_text(encoding="utf-8")),
                                  encoding="utf-8", newline="\n")
    print(f"written {HEADER_PATH.relative_to(ROOT)}")


if __name__ == "__main__":
    main()
