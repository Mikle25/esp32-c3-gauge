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
    monkeypatch.setenv("LOGS_DIR", str(tmp_path / "logs"))
    monkeypatch.delenv("SHEETS_URL", raising=False)
    monkeypatch.setenv("ENGINE_DIR", str(tmp_path / "engine"))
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
                                         ("post", "/api/publish"), ("get", "/api/device/settings"),
                                         ("post", "/api/device/log?trip=1"),
                                         ("post", "/api/engine"), ("get", "/api/dtc?q=ab"), ("get", "/api/device/dtc")])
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
    settings["pids"] = {f"1{i:03d}": override() for i in range(41)}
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


CSV = b"t_ms,RPM,SPD\n0,800.00,0.00\n1000,810.50,\n"


def post_log(client, body=CSV, trip=7, key=DEVICE_KEY):
    return client.post(f"/api/device/log?trip={trip}", content=body, headers={
        "Authorization": f"Bearer {key}", "Content-Type": "text/csv"})


def test_log_is_accepted_and_copied(client, tmp_path):
    answer = post_log(client)
    assert answer.status_code == 200
    assert answer.json()["rows"] == 2
    copies = list((tmp_path / "logs").glob("*.csv"))
    assert len(copies) == 1 and copies[0].read_bytes() == CSV


def test_log_goes_to_sheets(client, monkeypatch):
    sent = []
    monkeypatch.setattr(main.logs, "send_to_sheets", lambda name, header, rows: sent.append((name, header, rows)) or "S1")
    assert post_log(client).json()["sheet"] == "S1"
    name, header, rows = sent[0]
    assert name.endswith("UTC #7") and header == ["t_ms", "RPM", "SPD"]
    assert rows == [[0.0, 800.0, 0.0], [1000.0, 810.5, ""]]


def test_log_not_accepted_when_sheets_fail(client, monkeypatch, tmp_path):
    def broken(*_):
        raise RuntimeError("sheets down")
    monkeypatch.setattr(main.logs, "send_to_sheets", broken)
    assert post_log(client).status_code == 502  # прибор файл не удалит
    assert len(list((tmp_path / "logs").glob("*.csv"))) == 1  # копия уже есть: журнал не потерян


@pytest.mark.parametrize("body", [
    b"", b"t_ms,RPM\n", b"time,RPM\n1,2\n", b"t_ms,RPM\n1,abc\n", b"t_ms,RPM\n1\n", b"t_ms,RPM\n1,nan\n",
    b"t_ms,RPM\n1,inf\n", b"t_ms,RPM\n1,2\n3\n4,5\n",
    b"t_ms,A,B,C,D,E,F,G,H,I\n" + b"1,1,1,1,1,1,1,1,1,1\n", b"\xff\xfe", b"t_ms,RPM\n" + b"1,2\n" * 200_000,
])
def test_bad_logs_are_rejected(client, body):
    assert post_log(client, body).status_code == 422


def test_log_needs_device_key(client):
    assert post_log(client, key="x" * 32).status_code == 401
    assert client.post("/api/device/log?trip=1", content=CSV).status_code == 401


def test_sheets_script_is_called_with_token(monkeypatch):
    import io
    import logs
    seen = {}

    class Reply(io.BytesIO):
        def __enter__(self): return self
        def __exit__(self, *_): pass

    def fake_open(request, timeout):
        seen.update(body=json.loads(request.data), timeout=timeout)
        return Reply(b'{"ok": true, "sheet": "x"}')

    monkeypatch.setenv("SHEETS_URL", "https://script.example/exec")
    monkeypatch.setenv("SHEETS_TOKEN", "secret-token")
    monkeypatch.setattr(logs.urllib.request, "urlopen", fake_open)
    assert logs.send_to_sheets("n", ["t_ms", "A"], [[0.0, 1.0]]) == "x"
    assert seen["body"]["token"] == "secret-token" and seen["body"]["rows"] == [[0.0, 1.0]]


def test_torn_last_row_is_dropped(client):
    answer = post_log(client, b"t_ms,RPM\n0,800.00\n1000")  # обрыв: у последней строки нет столбца
    assert answer.status_code == 200 and answer.json()["rows"] == 1


def item(pid, **changes):
    return {"pid": pid, "label": "NEWX", "description": "d" * 100, "units": "bar", "data_type": "unsigned int",
            "multiply": 0.001, "divide": 1.0, "add": 0.0, "decimals": 2} | changes


COOLANT = item("4300", label="TMOT", units="C", data_type="unsigned char", multiply=0.75, add=-48.0, decimals=0)


def upload(client, catalog=None, dtc="021208 DME coding missing\n29E000 Mixture too lean\n"):
    return client.post("/api/engine", json={"catalog": catalog or [COOLANT, item("4B32")], "dtc": dtc})


def test_engine_files_change_picker_and_device_gets_faults(admin):
    assert admin.get("/api/device/dtc", headers={"Authorization": f"Bearer {DEVICE_KEY}"}).status_code == 404
    assert upload(admin).json() == {"parameters": 2, "faults": 2}
    rows = {row["pid"]: row for row in admin.get("/api/pids").json()}
    assert sorted(pid for pid, row in rows.items() if not row.get("absent")) == ["4300", "4B32"]
    assert rows["4807"]["absent"]  # нет у мотора: в списках выбора не предлагается
    assert rows["4300"]["label"] == "CLNT"  # формула та же: остаётся наша подпись
    assert admin.get("/api/dtc?q=29e0").json() == [{"code": "29E000", "text": "Mixture too lean"}]
    answer = admin.get("/api/device/dtc", headers={"Authorization": f"Bearer {DEVICE_KEY}"})
    assert answer.text.startswith("021208 ")


def test_publish_embeds_only_needed_definitions(admin):
    upload(admin)
    settings = factory()
    first_page(settings)["pids"] = ["4300", "4B32"]
    first_page(settings).pop("show", None)
    first_page(settings).pop("hideLabels", None)
    assert admin.post("/api/publish", json=settings).status_code == 200
    published = json.loads(device_get(admin).content)
    assert list(published["pids"]) == ["4B32"]  # 4300 прибор и так знает
    assert len(published["pids"]["4B32"]["description"]) == 60

    first_page(published)["pids"] = ["4300"]  # убрали со страницы — описание уходит из настроек
    assert admin.post("/api/publish", json=published).status_code == 200
    assert "pids" not in json.loads(device_get(admin).content)


def test_publish_still_reports_bad_settings(admin):
    upload(admin)
    settings = factory()
    first_page(settings)["pids"] = ["1234"]
    first_page(settings).pop("show", None)
    first_page(settings).pop("hideLabels", None)
    answer = admin.post("/api/publish", json=settings)
    assert answer.status_code == 422 and "1234" in answer.json()["detail"][0]["msg"]


@pytest.mark.parametrize("catalog,dtc", [
    ([item("0000")], "021208 x\n"), ([item("4B32"), item("4B32")], "021208 x\n"),
    ([item("4B32", divide=0)], "021208 x\n"), ([item("4B32")], "nonsense\n"), ([item("4B32")], ""),
    ([item("4B32")], "29E000 x\n021208 y\n"), ([item("4B32")], "021208 x\n021208 y\n"),
])
def test_bad_engine_files_are_rejected(admin, catalog, dtc):
    assert upload(admin, catalog, dtc).status_code == 422


def test_new_catalog_replaces_embedded_but_keeps_own_edits(admin):
    upload(admin)
    settings = factory()
    settings["log"] = {"pids": ["4B32", "4300"], "intervalMs": 1000}
    assert admin.post("/api/publish", json=settings).status_code == 200
    published = json.loads(device_get(admin).content)
    assert published["pids"]["4B32"]["auto"] is True

    upload(admin, [COOLANT, item("4B32", multiply=0.5)])  # формулу в каталоге исправили
    assert admin.post("/api/publish", json=published).status_code == 200
    again = json.loads(device_get(admin).content)
    assert again["pids"]["4B32"]["multiply"] == 0.5

    again["pids"]["4B32"] = override(multiply=7)  # правка владельца (без auto) сильнее каталога
    assert admin.post("/api/publish", json=again).status_code == 200
    assert json.loads(device_get(admin).content)["pids"]["4B32"]["multiply"] == 7


def test_publish_with_wrong_types_is_rejected_not_crashed(admin):
    upload(admin)
    settings = factory()
    settings["log"] = {"pids": [1, "4807"], "intervalMs": 1000}
    assert admin.post("/api/publish", json=settings).status_code == 422
