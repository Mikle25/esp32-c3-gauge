"""Опубликованные настройки: каждая ревизия — отдельный файл, ничего не перезаписывается.

Так нет устаревшего кэша, две публикации не затирают друг друга и остаётся история.
"""

import os
from pathlib import Path

PREFIX = "settings/"


class Conflict(Exception):
    """Эту ревизию уже кто-то опубликовал."""


def _name(revision: int) -> str:
    return f"{revision:010d}.json"  # нули впереди: имена сортируются как числа


class LocalStore:
    """Для запуска на компьютере и тестов."""

    def __init__(self, directory: str):
        self.directory = Path(directory)

    def latest(self) -> bytes | None:
        files = sorted(self.directory.glob("*.json"))
        return files[-1].read_bytes() if files else None

    def save(self, revision: int, data: bytes) -> None:
        self.directory.mkdir(parents=True, exist_ok=True)
        try:
            with (self.directory / _name(revision)).open("xb") as target:
                target.write(data)
        except FileExistsError:
            raise Conflict from None


class BlobStore:
    """Vercel Blob (приватное хранилище)."""

    def latest(self) -> bytes | None:
        from vercel.blob import sync as blob

        names = [item.pathname for item in blob.query_blobs(prefix=PREFIX)]
        return blob.get_blob(max(names), access="private").body if names else None

    def save(self, revision: int, data: bytes) -> None:
        from vercel import blob as errors
        from vercel.blob import sync as blob

        path = PREFIX + _name(revision)
        try:
            blob.put_blob(path, data, access="private", content_type="application/json")
        except errors.BlobError:
            if any(item.pathname == path for item in blob.query_blobs(prefix=path)):
                raise Conflict from None
            raise


class LocalLogs:
    def __init__(self, directory: str):
        self.directory = Path(directory)

    def save(self, name: str, data: bytes) -> None:
        self.directory.mkdir(parents=True, exist_ok=True)
        (self.directory / name).write_bytes(data)


class BlobLogs:
    def save(self, name: str, data: bytes) -> None:
        from vercel.blob import sync as blob

        blob.put_blob("logs/" + name, data, access="private", content_type="text/csv", allow_overwrite=True)


class LocalFiles:
    def __init__(self, directory: str):
        self.directory = Path(directory)

    def load(self, name: str) -> bytes | None:
        path = self.directory / name
        return path.read_bytes() if path.is_file() else None

    def save(self, name: str, data: bytes) -> None:
        self.directory.mkdir(parents=True, exist_ok=True)
        (self.directory / name).write_bytes(data)


class BlobFiles:
    def load(self, name: str) -> bytes | None:
        from vercel.blob import sync as blob

        path = "engine/" + name
        if not any(item.pathname == path for item in blob.query_blobs(prefix=path)):
            return None
        return blob.get_blob(path, access="private").body

    def save(self, name: str, data: bytes) -> None:
        from vercel.blob import sync as blob

        blob.put_blob("engine/" + name, data, access="private", content_type="text/plain", allow_overwrite=True)


def engine_files():
    """Каталог параметров и словарь ошибок мотора."""
    if os.environ.get("VERCEL"):
        return BlobFiles()
    return LocalFiles(os.environ.get("ENGINE_DIR", ".data/engine/uploaded"))


def logs():
    """Копии принятых журналов (пригодятся для разбора позже)."""
    if os.environ.get("VERCEL"):
        return BlobLogs()
    return LocalLogs(os.environ.get("LOGS_DIR", ".data/logs"))


def store():
    # на Vercel диск временный: там только Blob, без запасного варианта
    if os.environ.get("VERCEL"):
        return BlobStore()
    return LocalStore(os.environ.get("SETTINGS_DIR", ".data/settings"))
