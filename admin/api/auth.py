"""Вход в админку по паролю и ключ устройства. Оба задаются переменными окружения."""

import hashlib
import hmac
import os
import time

from fastapi import Cookie, Header, HTTPException

SESSION_S = 7 * 24 * 3600
MIN_PASSWORD, MIN_DEVICE_KEY = 12, 24


def secrets() -> tuple[str, str]:
    password, key = os.environ.get("ADMIN_PASSWORD", ""), os.environ.get("DEVICE_KEY", "")
    if len(password) < MIN_PASSWORD or len(key) < MIN_DEVICE_KEY:
        raise HTTPException(503, f"set ADMIN_PASSWORD ({MIN_PASSWORD}+ chars) and DEVICE_KEY ({MIN_DEVICE_KEY}+ chars)")
    return password, key


def same(a: str, b: str) -> bool:
    return hmac.compare_digest(a.encode(), b.encode())


def _sign(expires: str) -> str:
    # ключ устройства в подписи: по перехваченной cookie пароль не подобрать
    secret = hashlib.sha256("\0".join(secrets()).encode()).digest()
    return hmac.new(secret, expires.encode(), hashlib.sha256).hexdigest()


def new_session() -> str:
    expires = str(int(time.time()) + SESSION_S)
    return f"{expires}.{_sign(expires)}"


def require_admin(session: str = Cookie(default="")) -> None:
    expires, _, signature = session.partition(".")
    if not (expires.isdigit() and same(signature, _sign(expires)) and int(expires) > time.time()):
        raise HTTPException(401, "login required")


def require_device(authorization: str = Header(default="")) -> None:
    if not same(authorization, f"Bearer {secrets()[1]}"):
        raise HTTPException(401, "bad device key")
