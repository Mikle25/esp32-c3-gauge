"""Серверная часть админки: вход, настройки, публикация и выдача настроек устройству."""

import json
import os
import time

from fastapi import Depends, FastAPI, HTTPException, Response
from pydantic import BaseModel, Field

import auth
from settings_model import CATALOG, FACTORY, Settings
from storage import Conflict, store

LOGIN_DELAY_S = 1  # замедляет подбор пароля

app = FastAPI(docs_url=None, redoc_url=None, openapi_url=None)


class Login(BaseModel):
    password: str = Field(max_length=200)


@app.get("/api/health")
def health() -> dict:
    return {"ok": True}


@app.post("/api/login")
def login(body: Login, response: Response) -> dict:
    password, _ = auth.secrets()
    if not auth.same(body.password, password):
        time.sleep(LOGIN_DELAY_S)
        raise HTTPException(401, "wrong password")
    response.set_cookie("session", auth.new_session(), max_age=auth.SESSION_S, httponly=True,
                        samesite="strict", secure=bool(os.environ.get("VERCEL")))
    return {"ok": True}


@app.post("/api/logout")
def logout(response: Response) -> dict:
    response.delete_cookie("session")
    return {"ok": True}


@app.get("/api/settings", dependencies=[Depends(auth.require_admin)])
def current_settings() -> dict:
    data = store().latest()
    # опубликованное до появления журнала не содержит log
    return {"log": FACTORY["log"], **json.loads(data)} if data else FACTORY


@app.get("/api/pids", dependencies=[Depends(auth.require_admin)])
def pid_catalog() -> list:
    return CATALOG


@app.post("/api/publish", dependencies=[Depends(auth.require_admin)])
def publish(settings: Settings) -> dict:
    """revision в запросе — та, которую редактировали; сервер присваивает следующую."""
    storage = store()
    data = storage.latest()
    latest = json.loads(data)["revision"] if data else 0
    conflict = HTTPException(409, "settings were changed elsewhere, reload the page")
    if settings.revision != latest:
        raise conflict
    published = settings.model_copy(update={"revision": latest + 1})
    try:
        storage.save(published.revision, published.dump())
    except Conflict:
        raise conflict from None
    return {"revision": published.revision}


@app.get("/api/device/settings", dependencies=[Depends(auth.require_device)])
def device_settings() -> Response:
    data = store().latest()
    if not data:
        raise HTTPException(404, "nothing published yet")
    return Response(data, media_type="application/json", headers={"Cache-Control": "no-store"})
