"""Журналы записи (RECORD): проверка CSV и передача в Google Sheets.

В таблицу строки уходят через скрипт Apps Script (адрес SHEETS_URL, пароль SHEETS_TOKEN в переменных
Vercel). Без SHEETS_URL таблица не используется, остаётся копия в хранилище.
"""

import json
import math
import os
import urllib.request
from datetime import datetime, timezone

MAX_BYTES = 600_000
MAX_ROWS = 20_000
MAX_COLUMNS = 9  # t_ms и до 8 параметров
SHEETS_TIMEOUT_S = 25


class BadLog(ValueError):
    pass


def parse_csv(data: bytes) -> tuple[list[str], list[list[str | float]]]:
    """Проверяет присланный файл; пустая ячейка остаётся пустой строкой."""
    if len(data) > MAX_BYTES:
        raise BadLog("file is too big")
    try:
        lines = data.decode("utf-8").splitlines()
    except UnicodeDecodeError:
        raise BadLog("file is not text") from None
    if len(lines) < 2 or len(lines) - 1 > MAX_ROWS:
        raise BadLog("no rows or too many rows")
    header = lines[0].split(",")
    if header[0] != "t_ms" or not 2 <= len(header) <= MAX_COLUMNS or any(not name for name in header):
        raise BadLog("bad header")
    if len(lines[-1].split(",")) != len(header):
        lines.pop()  # обрыв питания при записи: последняя строка недописана
    rows = []
    for line in lines[1:]:
        cells = line.split(",")
        if len(cells) != len(header):
            raise BadLog("row width differs from header")
        try:
            rows.append([float(cell) if cell else "" for cell in cells])
        except ValueError:
            raise BadLog("cell is not a number") from None
        if not all(cell == "" or math.isfinite(cell) for cell in rows[-1]):
            raise BadLog("cell is not a finite number")
    if not rows:
        raise BadLog("no rows")
    return header, rows


def sheet_name(trip: int, now: datetime | None = None) -> str:
    """Дату ставит сервер: у прибора часов нет."""
    stamp = (now or datetime.now(timezone.utc)).strftime("%Y-%m-%d %H:%M")
    return f"{stamp} UTC #{trip}"


def send_to_sheets(name: str, header: list[str], rows: list[list[str | float]]) -> str | None:
    """Имя созданного листа; None — таблица не подключена. Любая ошибка — исключение."""
    url = os.environ.get("SHEETS_URL")
    if not url:
        return None
    payload = json.dumps({"token": os.environ.get("SHEETS_TOKEN", ""), "name": name, "header": header, "rows": rows})
    request = urllib.request.Request(url, payload.encode(), {"Content-Type": "application/json"})
    # urllib идёт по редиректу Apps Script сам
    with urllib.request.urlopen(request, timeout=SHEETS_TIMEOUT_S) as response:  # noqa: S310 (адрес из переменной окружения)
        answer = json.loads(response.read())
    if answer.get("ok") is not True:
        raise RuntimeError(f"sheets refused: {answer.get('error', 'unknown')}")
    return answer.get("sheet")
