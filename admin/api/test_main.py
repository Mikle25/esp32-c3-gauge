import copy
import json

import pytest
from fastapi.testclient import TestClient

import main
from settings_model import FACTORY

PASSWORD = "correct-horse-battery"
DEVICE_KEY = "d" * 32


@pytest.fixture
def client(monkeypatch, tmp_path):
    monkeypatch.setenv("ADMIN_PASSWORD", PASSWORD)
    monkeypatch.setenv("DEVICE_KEY", DEVICE_KEY)
    monkeypatch.setenv("SETTINGS_DIR", str(tmp_path))
    monkeypatch.delenv("VERCEL", raising=False)
    monkeypatch.setattr(main, "LOGIN_DELAY_S", 0)
    return TestClient(main.app)


@pytest.fixture
def admin(client):
    assert client.post("/api/login", json={"password": PASSWORD}).status_code == 200
    return client


def device_get(client, key=DEVICE_KEY):
    return client.get("/api/device/settings", headers={"Authorization": f"Bearer {key}"})


def factory():
    return copy.deepcopy(FACTORY)


def first_page(settings):
    return settings["profiles"][0]["pages"][0]


def test_health(client):
    assert client.get("/api/health").json() == {"ok": True}


@pytest.mark.parametrize("method,path", [("get", "/api/settings"), ("get", "/api/pids"),
                                         ("post", "/api/publish"), ("get", "/api/device/settings")])
def test_closed_without_credentials(client, method, path):
    assert getattr(client, method)(path).status_code == 401


def test_wrong_password_and_forged_cookie(client):
    assert client.post("/api/login", json={"password": "wrong"}).status_code == 401
    client.cookies.set("session", "9999999999.abc")
    assert client.get("/api/settings").status_code == 401


def test_wrong_device_key(client):
    assert device_get(client, "x" * 32).status_code == 401


def test_not_configured(client, monkeypatch):
    monkeypatch.setenv("ADMIN_PASSWORD", "short")
    assert client.post("/api/login", json={"password": "short"}).status_code == 503


def test_logout(admin):
    admin.post("/api/logout")
    assert admin.get("/api/settings").status_code == 401


def test_factory_until_first_publish(admin):
    assert admin.get("/api/settings").json() == FACTORY
    assert device_get(admin).status_code == 404


def test_publish_reaches_device_with_next_revision(admin):
    settings = factory()
    settings["profiles"][0]["name"] = "CITY"
    assert admin.post("/api/publish", json=settings).json() == {"revision": 1}
    response = device_get(admin)
    assert response.json()["revision"] == 1
    assert response.json()["profiles"][0]["name"] == "CITY"
    assert b'": ' not in response.content  # компактно: у прибора лимит на размер файла
    assert admin.get("/api/settings").json()["revision"] == 1


def test_stale_publish_is_rejected(admin):
    assert admin.post("/api/publish", json=factory()).status_code == 200
    assert admin.post("/api/publish", json=factory()).status_code == 409


# те же случаи, что отвергает разбор на приборе (test/test_settings)
@pytest.mark.parametrize("change", [
    lambda s: s.update(schemaVersion=2),
    lambda s: s.update(profiles=[]),
    lambda s: s["profiles"][0].update(pages=[]),
    lambda s: s["profiles"][0].update(name="X" * 16),
    lambda s: first_page(s).update(label=""),
    lambda s: first_page(s).update(label="X" * 32),
    lambda s: first_page(s).update(label="Давление"),  # на экране только латиница
    lambda s: first_page(s).update(pids=[], show=None, hideLabels=None),
    lambda s: first_page(s).update(pids=["4807", "4807"], show=None),
    lambda s: first_page(s).update(pids=["1234"], show=None),  # нет в таблице
    lambda s: first_page(s).update(show=["4807"]),
    lambda s: first_page(s).update(extra=1),
])
def test_rejects_bad_settings(admin, change):
    settings = factory()
    change(settings)
    assert admin.post("/api/publish", json=settings).status_code == 422
    assert device_get(admin).status_code == 404


def test_rejects_too_many_distinct_pids(admin):
    ids = [row["pid"] for row in admin.get("/api/pids").json()][:44]
    settings = factory()
    settings["profiles"] = [{"name": "A", "pages": [{"label": "X", "pids": ids[i:i + 4]} for i in range(0, 44, 4)]}]
    assert admin.post("/api/publish", json=settings).status_code == 422


def override(**changes):
    record = {"label": "NEW", "description": "d", "units": "bar", "data_type": "unsigned int",
              "multiply": 1, "divide": 10, "add": 0, "decimals": 1}
    return {**record, **changes}


def test_added_pid_can_be_used_and_disabled_cannot(admin):
    settings = factory()
    settings["pids"] = {"1234": override()}
    first_page(settings).update(pids=["1234"], show=None, hideLabels=None)
    assert admin.post("/api/publish", json=settings).status_code == 200
    assert json.loads(device_get(admin).content)["pids"]["1234"]["divide"] == 10
    settings.update(revision=1, pids={"1234": override(disabled=True)})
    assert admin.post("/api/publish", json=settings).status_code == 422


@pytest.mark.parametrize("bad", [{"divide": 0}, {"data_type": "float"}, {"decimals": 7}, {"label": ""},
                                 {"label": "TOOLONG"}, {"units": "0123456789x"}])
def test_rejects_bad_pid_override(admin, bad):
    settings = factory()
    settings["pids"] = {"4300": override(**bad)}
    assert admin.post("/api/publish", json=settings).status_code == 422


def test_table_pid_keeps_its_data_type(admin):
    settings = factory()
    settings["pids"] = {"4300": override(data_type="unsigned int")}
    assert admin.post("/api/publish", json=settings).status_code == 422
    settings["pids"] = {"4300": override(data_type="unsigned char")}
    assert admin.post("/api/publish", json=settings).status_code == 200


def test_rejects_too_many_overrides(admin):
    settings = factory()
    settings["pids"] = {f"1{i:03d}": override() for i in range(25)}
    assert admin.post("/api/publish", json=settings).status_code == 422


def test_log_settings_reach_device(admin):
    settings = factory()
    settings["log"] = {"pids": ["4300", "5822"], "intervalMs": 500}
    assert admin.post("/api/publish", json=settings).status_code == 200
    assert json.loads(device_get(admin).content)["log"] == {"pids": ["4300", "5822"], "intervalMs": 500}


def test_settings_without_log_get_the_default(admin):
    settings = factory()
    del settings["log"]
    assert admin.post("/api/publish", json=settings).status_code == 200
    assert json.loads(device_get(admin).content)["log"] == FACTORY["log"]


@pytest.mark.parametrize("log", [
    {"pids": [], "intervalMs": 1000},
    {"pids": ["4300", "4300"], "intervalMs": 1000},
    {"pids": ["1234"], "intervalMs": 1000},  # нет в таблице
    {"pids": ["4300"], "intervalMs": 199},
    {"pids": ["4300"], "intervalMs": 499},  # один запрос и запас для тревог
    {"pids": ["4300"], "intervalMs": 60001},
    {"pids": FACTORY["log"]["pids"], "intervalMs": 1249},  # 8 PID быстрее 1250 мс не успеть
    {"pids": ["4300"] * 9, "intervalMs": 5000},
])
def test_rejects_bad_log(admin, log):
    settings = factory()
    settings["log"] = log
    assert admin.post("/api/publish", json=settings).status_code == 422


def test_pid_catalog(admin):
    rows = admin.get("/api/pids").json()
    assert len(rows) > 300
    assert rows[0].keys() >= {"pid", "label", "units", "description", "multiply", "divide"}
