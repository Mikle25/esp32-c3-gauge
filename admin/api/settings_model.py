"""Формат настроек прибора и его проверка. Пределы те же, что в lib/gauge_core/src/gauge_core/settings.h."""

import csv
import json
from pathlib import Path
from typing import Annotated, Literal

from pydantic import AfterValidator, BaseModel, ConfigDict, Field, model_validator

HERE = Path(__file__).resolve().parent
MAX_PROFILES, MAX_PAGES, PAGE_PIDS = 4, 12, 4
MAX_DISTINCT_PIDS = 40
MAX_OVERRIDES = 40
MAX_LOG_PIDS = 8
MIN_LOG_INTERVAL_MS, MAX_LOG_INTERVAL_MS = 200, 60000
LOG_MS_PER_REQUEST = 250  # расчёт: запрос к машине ~250 мс и несёт 2 PID; один запрос на цикл оставлен тревогам
MAX_BYTES = 16384

# pids.csv и factory.json — копии из прошивки, их делает tools/gen_pids.py
with (HERE / "pids.csv").open(encoding="utf-8-sig", newline="") as source:
    CATALOG = list(csv.DictReader(source))
KNOWN_PIDS = {row["pid"] for row in CATALOG}
DATA_TYPE_OF = {row["pid"]: row["data_type"] for row in CATALOG}
FACTORY = json.loads((HERE / "factory.json").read_text(encoding="utf-8"))



def not_empty_pid(value: str) -> str:
    if value == "0000":
        raise ValueError("PID 0000 means empty")
    return value


Pid = Annotated[str, Field(pattern=r"^[0-9A-F]{4}$"), AfterValidator(not_empty_pid)]
PidList = Annotated[list[Pid], Field(min_length=1, max_length=PAGE_PIDS)]


def text(max_length, min_length=1):
    # на экране только латиница: печатные символы ASCII
    return Annotated[str, Field(min_length=min_length, max_length=max_length, pattern=r"^[ -~]*$")]


class Strict(BaseModel):
    model_config = ConfigDict(extra="forbid", allow_inf_nan=False)


class Page(Strict):
    label: text(31)
    pids: PidList
    show: PidList | None = None
    hideLabels: PidList | None = None

    @model_validator(mode="after")
    def check_pids(self):
        for name, values in (("pids", self.pids), ("show", self.show), ("hideLabels", self.hideLabels)):
            if values and len(set(values)) != len(values):
                raise ValueError(f"{name}: a PID is repeated")
        if self.show and sorted(self.show) != sorted(self.pids):
            raise ValueError("show must contain the same PIDs as pids")
        return self


class Profile(Strict):
    name: text(15)
    pages: Annotated[list[Page], Field(min_length=1, max_length=MAX_PAGES)]


class PidOverride(Strict):
    """Своя версия параметра из таблицы или новый параметр."""

    label: text(5)
    description: str = Field(default="", max_length=120)
    units: text(10, 0) = ""
    data_type: Literal["BITFIELD", "unsigned char", "signed char", "unsigned int",
                       "signed int", "unsigned long", "signed long"]
    multiply: float
    divide: float
    add: float
    decimals: int = Field(ge=0, le=6)
    disabled: bool = False
    checked: bool = False  # проверен на машине
    auto: bool = False  # описание вложено из каталога мотора: при публикации собирается заново

    @model_validator(mode="after")
    def check_divide(self):
        if self.divide == 0:
            raise ValueError("divide must not be 0")
        return self


class Log(Strict):
    """Что и как часто писать по RECORD."""

    pids: Annotated[list[Pid], Field(min_length=1, max_length=MAX_LOG_PIDS)]
    intervalMs: int = Field(ge=MIN_LOG_INTERVAL_MS, le=MAX_LOG_INTERVAL_MS)

    @model_validator(mode="after")
    def check_log(self):
        if len(set(self.pids)) != len(self.pids):
            raise ValueError("log: a PID is repeated")
        floor = max(MIN_LOG_INTERVAL_MS, ((len(self.pids) + 1) // 2 + 1) * LOG_MS_PER_REQUEST)
        if self.intervalMs < floor:
            raise ValueError(f"log: {len(self.pids)} PIDs cannot be read faster than every {floor} ms")
        return self


class Settings(Strict):
    schemaVersion: Literal[1]
    revision: int = Field(ge=0)
    log: Log = Log(**FACTORY["log"])
    profiles: Annotated[list[Profile], Field(min_length=1, max_length=MAX_PROFILES)]
    pids: Annotated[dict[Pid, PidOverride], Field(max_length=MAX_OVERRIDES)] = {}

    def dump(self) -> bytes:
        data = self.model_dump(exclude_none=True)
        if not data["pids"]:
            del data["pids"]
        return json.dumps(data, separators=(",", ":")).encode()

    @model_validator(mode="after")
    def check_whole(self):
        used = {pid for profile in self.profiles for page in profile.pages for pid in page.pids} | set(self.log.pids)
        disabled = {pid for pid, item in self.pids.items() if item.disabled}
        unknown = used - KNOWN_PIDS - set(self.pids)
        if unknown:
            raise ValueError(f"unknown PID: {', '.join(sorted(unknown))}")
        retyped = sorted(pid for pid, item in self.pids.items() if DATA_TYPE_OF.get(pid, item.data_type) != item.data_type)
        if retyped:  # длину ответа задаёт машина: с другим типом разбор запроса ломается
            raise ValueError(f"data type of a table PID cannot change: {', '.join(retyped)}")
        if used & disabled:
            raise ValueError(f"disabled PID is used on a page or in the log: {', '.join(sorted(used & disabled))}")
        if len(used) > MAX_DISTINCT_PIDS:
            raise ValueError(f"{len(used)} different PIDs on pages and in the log, the device holds {MAX_DISTINCT_PIDS}")
        if len(self.dump()) > MAX_BYTES:
            raise ValueError(f"settings are larger than {MAX_BYTES} bytes")
        return self
