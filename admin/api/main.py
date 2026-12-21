"""Серверная часть админки: вход, настройки, публикация и выдача настроек устройству."""

import json
import logging
import os
import time
from typing import Annotated

from fastapi import Body, Depends, FastAPI, HTTPException, Query, Response
from fastapi.exceptions import RequestValidationError
from pydantic import BaseModel, Field, ValidationError

import auth
import engine
import logs
from settings_model import FACTORY, Settings
from storage import Conflict, engine_files, store
from storage import logs as log_copies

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
    return engine.picker_rows(engine.read_catalog(engine_files().load(engine.CATALOG_NAME)))


class EngineUpload(BaseModel):
    catalog: list = Field(max_length=engine.MAX_CATALOG)
    dtc: str = Field(max_length=engine.MAX_DTC_BYTES)


@app.post("/api/engine", dependencies=[Depends(auth.require_admin)])
def upload_engine(body: EngineUpload) -> dict:
    try:
        catalog, dtc = engine.check_catalog(body.catalog), engine.check_dtc(body.dtc)
    except (engine.BadFile, ValidationError) as error:
        detail = str(error) if isinstance(error, engine.BadFile) else "catalog has a bad parameter"
        raise HTTPException(422, detail) from None
    files = engine_files()
    files.save(engine.CATALOG_NAME, catalog)
    files.save(engine.DTC_NAME, dtc)
    return {"parameters": len(body.catalog), "faults": dtc.count(b"\n")}


@app.get("/api/dtc", dependencies=[Depends(auth.require_admin)])
def find_faults(q: Annotated[str, Query(min_length=2, max_length=60)]) -> list:
    lines = (engine_files().load(engine.DTC_NAME) or b"").decode("ascii").splitlines()
    needle = q.lower()
    return [{"code": line[:6], "text": line[7:]} for line in lines if needle in line.lower()][:50]


@app.get("/api/device/dtc", dependencies=[Depends(auth.require_device)])
def device_dtc() -> Response:
    data = engine_files().load(engine.DTC_NAME)
    if not data:
        raise HTTPException(404, "no fault list uploaded")
    return Response(data, media_type="text/plain", headers={"Cache-Control": "no-store"})


@app.post("/api/publish", dependencies=[Depends(auth.require_admin)])
def publish(body: Annotated[dict, Body()]) -> dict:
    """revision в запросе — та, которую редактировали; сервер присваивает следующую."""
    catalog = engine.read_catalog(engine_files().load(engine.CATALOG_NAME))
    try:
        settings = Settings.model_validate(engine.embed(body, catalog))
    except ValidationError as error:
        raise RequestValidationError([{**item, "loc": ("body", *item["loc"])} for item in
                                      error.errors(include_url=False, include_context=False, include_input=False)]) from None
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


@app.post("/api/device/log", dependencies=[Depends(auth.require_device)])
def device_log(body: Annotated[bytes, Body(media_type="text/csv")], trip: Annotated[int, Query(ge=0, le=10_000_000)]) -> dict:
    """Журнал записи от прибора. 200 — принят: прибор после этого удаляет файл."""
    try:
        header, rows = logs.parse_csv(body)
    except logs.BadLog as error:
        raise HTTPException(422, str(error)) from None
    name = logs.sheet_name(trip)
    try:
        log_copies().save(name.replace(" ", "_").replace(":", "-").replace("#", "t") + ".csv", body)
        sheet = logs.send_to_sheets(name, header, rows)
    except Exception:  # любая ошибка: прибор оставит файл и отправит позже
        logging.getLogger("uvicorn.error").exception("log upload failed")
        raise HTTPException(502, "could not store the log") from None
    return {"ok": True, "rows": len(rows), "sheet": sheet}
