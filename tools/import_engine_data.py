#!/usr/bin/env python3
"""Из базы bmw-unified-db (https://github.com/gediz/bmw-unified-db) делает два файла для админки:
каталог параметров мотора (catalog.json) и словарь ошибок (dtc.txt).

    python3 tools/import_engine_data.py путь/к/bmw.sqlite mevd1724

Данные принадлежат BMW: результат лежит в .data/ (не в git) и загружается только в вашу админку.
"""

import json
import sqlite3
import sys
from pathlib import Path

COLUMNS = ["ARG", "ID", "RESULTNAME", "INFO", "EINHEIT", "LABEL", "LH", "DATENTYP", "NAME", "MUL", "DIV",
           "ADD", "SG_ADR", "SERVICE", "ARG_TABELLE", "RES_TABELLE"]
DATA_TYPES = {"unsigned char", "signed char", "unsigned int", "signed int", "unsigned long", "signed long"}
TO_BAR = {"hPa": 0.001, "mbar": 0.001, "kPa": 0.01, "MPa": 10.0}
DTC_TEXT_MAX = 60
ASCII = str.maketrans({"ä": "ae", "ö": "oe", "ü": "ue", "Ä": "Ae", "Ö": "Oe", "Ü": "Ue", "ß": "ss", "°": "",
                       "µ": "u", "²": "^2", "³": "^3"})


def ascii_text(value: str) -> str:
    return " ".join(value.translate(ASCII).encode("ascii", "ignore").decode().split())


def decimals_for(step: float, units: str) -> int:
    if units == "bar":
        return 2
    if step >= 1:
        return 0
    if step >= 0.1:
        return 1
    return 2 if step >= 0.001 else 3


def parameter(cells: list[str]) -> dict | None:
    """Простой параметр: одно число в ответе на 22 xxxx. Остальное прибор разбирать не умеет."""
    row = dict(zip(COLUMNS, cells))
    pid = row["ID"].upper().removeprefix("0X")
    if len(pid) != 4 or pid == "0000" or row["DATENTYP"] not in DATA_TYPES or row["RES_TABELLE"] != "-" \
            or "22" not in row["SERVICE"].split(";"):
        return None
    try:
        # "-" — формула не нужна (состояния и счётчики): берём как есть
        multiply, divide, add = (float(default if row[name] == "-" else row[name])
                                 for name, default in (("MUL", 1), ("DIV", 1), ("ADD", 0)))
    except ValueError:
        return None
    if divide == 0:
        return None
    units = "" if row["EINHEIT"] == "-" else row["EINHEIT"]
    scale = TO_BAR.get(units)
    if scale:
        multiply, add, units = multiply * scale, add * scale, "bar"
    units = ascii_text(units)[:10]
    label = "".join(c for c in ascii_text(row["LABEL"]).upper() if c.isalnum())[:5] or pid
    return {"pid": pid, "label": label, "description": ascii_text(row["INFO"])[:120], "units": units,
            "data_type": row["DATENTYP"], "multiply": multiply, "divide": divide, "add": add,
            "decimals": decimals_for(abs(multiply / divide), units)}


def catalog(db: sqlite3.Connection, sgbd: str) -> list[dict]:
    found: dict[str, list] = {}
    for (cells,) in db.execute('select cells from table_row where sgbd=? and "table"=\'SG_FUNKTIONEN\' order by idx',
                               (sgbd,)):
        row = json.loads(cells)
        pid = row[1].upper().removeprefix("0X")
        if row not in found.setdefault(pid, []):
            found[pid].append(row)
    # несколько разных строк на один PID — ответ из нескольких полей
    items = (parameter(rows[0]) for rows in found.values() if len(rows) == 1)
    return sorted((item for item in items if item), key=lambda item: item["pid"])


def dtc_lines(db: sqlite3.Connection, sgbd: str) -> list[str]:
    """Строки "XXXXXX текст", по возрастанию кода. Английский текст, если он есть."""
    texts: dict[str, str] = {}
    for code, german, english in db.execute("select code, location_text, location_text_en from dtc where sgbd=?", (sgbd,)):
        code = code.upper().removeprefix("0X")
        text = ascii_text(english or german or "")[:DTC_TEXT_MAX]
        if len(code) == 6 and text and (english or code not in texts):
            texts[code] = text
    return [f"{code} {text}" for code, text in sorted(texts.items())]


def main(argv: list[str]) -> int:
    if len(argv) not in (3, 4):
        print(__doc__)
        return 2
    database, sgbd = Path(argv[1]), argv[2]
    out = Path(argv[3]) if len(argv) == 4 else Path(__file__).resolve().parent.parent / ".data" / "engine" / sgbd
    db = sqlite3.connect(f"file:{database.resolve()}?mode=ro", uri=True)
    items, lines = catalog(db, sgbd), dtc_lines(db, sgbd)
    if not items:
        print(f"в базе нет параметров для {sgbd}")
        return 1
    out.mkdir(parents=True, exist_ok=True)
    (out / "catalog.json").write_text(json.dumps(items, separators=(",", ":")), encoding="utf-8")
    (out / "dtc.txt").write_text("".join(line + "\n" for line in lines), encoding="ascii")
    print(f"{len(items)} параметров и {len(lines)} кодов ошибок: {out}")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
