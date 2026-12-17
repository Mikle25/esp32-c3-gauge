#!/usr/bin/env python3
"""Имитатор устройства: забирает настройки из админки так же, как будет делать плата.

DEVICE_KEY=... python3 tools/device_emulator.py https://адрес-админки
"""

import json
import os
import sys
import urllib.error
import urllib.request
from pathlib import Path

MAX_BYTES = 16384
DEFAULT_FILE = Path(__file__).resolve().parent.parent / ".data" / "device_settings.json"


def revision_of(data: bytes) -> int:
    """Ревизия настроек; ValueError на очевидно негодном ответе (полный разбор делает прошивка)."""
    if len(data) > MAX_BYTES:
        raise ValueError("settings are too large")
    settings = json.loads(data)
    if not isinstance(settings, dict) or settings.get("schemaVersion") != 1 or not settings.get("profiles"):
        raise ValueError("unsupported settings")
    return int(settings["revision"])


def apply(data: bytes, path: Path) -> int:
    """Проверить -> записать во временный файл -> заменить. Старые настройки при ошибке остаются."""
    revision = revision_of(data)
    path.parent.mkdir(parents=True, exist_ok=True)
    temporary = path.with_suffix(".tmp")
    temporary.write_bytes(data)
    temporary.replace(path)
    return revision


class NoRedirect(urllib.request.HTTPRedirectHandler):
    def redirect_request(self, *args):
        return None  # иначе ключ уйдёт по новому адресу


def fetch(url: str, key: str) -> bytes:
    if not url.startswith(("https://", "http://localhost:", "http://127.0.0.1:")):
        raise ValueError("use https://, the key must not travel in clear text")
    request = urllib.request.Request(f"{url.rstrip('/')}/api/device/settings",
                                     headers={"Authorization": f"Bearer {key}"})
    with urllib.request.build_opener(NoRedirect).open(request, timeout=20) as response:
        return response.read(MAX_BYTES + 1)


def main() -> int:
    key = os.environ.get("DEVICE_KEY", "")
    if len(sys.argv) != 2 or not key:
        print(__doc__)
        return 2
    try:
        data = fetch(sys.argv[1], key)
        revision = apply(data, DEFAULT_FILE)
    except (urllib.error.URLError, OSError, ValueError, KeyError) as error:
        print(f"sync failed, old settings kept: {error}")
        return 1
    print(f"revision {revision}")
    for profile in json.loads(data)["profiles"]:
        print(f"  {profile['name']}: {', '.join(page['label'] for page in profile['pages'])}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
