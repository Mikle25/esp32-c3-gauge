"""Файлы мотора, загруженные владельцем: каталог параметров и словарь ошибок (tools/import_engine_data.py).

Их содержимое принадлежит BMW: лежат только в приватном хранилище, в репозитории их нет.
Каталог в настройки прибора целиком не попадает — только описания выбранных PID (embed).
"""

import json
import re

from pydantic import Field, TypeAdapter

from settings_model import CATALOG, Pid, PidOverride

CATALOG_NAME, DTC_NAME = "catalog.json", "dtc.txt"
MAX_CATALOG = 3000
MAX_DTC_BYTES = 100_000  # прибор хранит словарь во флеше рядом с журналами
DTC_LINE = re.compile(r"^[0-9A-F]{6} [ -~]{1,60}$")
DESCRIPTION_MAX = 60  # в настройках прибора описание укорачиваем: файл ограничен
BUILTIN = {row["pid"]: row for row in CATALOG}


class CatalogItem(PidOverride):
    pid: Pid


_catalog = TypeAdapter(list[CatalogItem])


class BadFile(ValueError):
    pass


def check_catalog(items: list) -> bytes:
    parsed = _catalog.validate_python(items)
    if not 0 < len(parsed) <= MAX_CATALOG or len({item.pid for item in parsed}) != len(parsed):
        raise BadFile("catalog is empty, too long or has repeated PIDs")
    fields = {"pid", "label", "description", "units", "data_type", "multiply", "divide", "add", "decimals"}
    return json.dumps([item.model_dump(include=fields) for item in parsed], separators=(",", ":")).encode()


def check_dtc(text: str) -> bytes:
    lines = text.splitlines()
    codes = [line[:6] for line in lines]
    # прибор прекращает поиск на первом коде больше искомого: порядок обязателен
    if not lines or len(text) > MAX_DTC_BYTES or not all(DTC_LINE.match(line) for line in lines) \
            or codes != sorted(set(codes)):
        raise BadFile("fault list is empty, too big or has a bad line")
    return "".join(line + "\n" for line in lines).encode("ascii")


def read_catalog(data: bytes | None) -> dict[str, dict]:
    return {item["pid"]: item for item in json.loads(data)} if data else {}


def _same_formula(builtin: dict, item: dict) -> bool:
    """Та же формула, что зашита в прошивку: тогда описание прибору не нужно."""
    def scale(row):
        return float(row["multiply"]) / float(row["divide"])

    return (builtin["data_type"] == item["data_type"]
            and abs(scale(builtin) - scale(item)) <= 2e-3 * max(abs(scale(builtin)), abs(scale(item)))
            and abs(float(builtin["add"]) - float(item["add"])) < 1e-3)


def differs(pid: str, item: dict) -> bool:
    """Нужно ли прибору описание из каталога. Тип данных табличного PID менять нельзя."""
    builtin = BUILTIN.get(pid)
    return builtin is None or (builtin["data_type"] == item["data_type"] and not _same_formula(builtin, item))


def picker_rows(catalog: dict[str, dict]) -> list:
    """Что предлагать в админке. Параметры прошивки, которых нет у мотора, помечены absent:
    в списках выбора их нет, но уже выбранный остаётся с подписью."""
    if not catalog:
        return CATALOG
    rows = []
    for pid, item in sorted(catalog.items()):
        rows.append(BUILTIN[pid] if pid in BUILTIN and not differs(pid, item) else item)
    return rows + [row | {"absent": True} for pid, row in BUILTIN.items() if pid not in catalog]


def _definition(item: dict) -> dict:
    fields = ("label", "units", "data_type", "multiply", "divide", "add", "decimals")
    return {name: item[name] for name in fields} | {"description": item.get("description", "")[:DESCRIPTION_MAX], "auto": True}


def embed(settings: dict, catalog: dict[str, dict]) -> dict:
    """Заново вкладывает описания выбранных PID из каталога (записи с auto).

    Правки владельца (без auto) не трогаем. Кривые данные не исправляем — их отклонит проверка настроек.
    """
    try:
        used = [pid for profile in settings["profiles"] for page in profile["pages"] for pid in page["pids"]]
        used += settings.get("log", {}).get("pids", [])
        used = sorted({pid for pid in used if isinstance(pid, str)})
        records = settings.get("pids", {})
        if not catalog:
            return settings
        own = {pid: record for pid, record in records.items() if not record.get("auto")}
    except (KeyError, TypeError, AttributeError):
        return settings
    added = {pid: _definition(catalog[pid]) for pid in used if pid not in own and pid in catalog and differs(pid, catalog[pid])}
    return settings | {"pids": own | added}
