"use client";

import { useEffect, useState } from "react";
import { api } from "./api";
import Log from "./Log";
import Pids from "./Pids";
import Profiles from "./Profiles";

export default function Home() {
  const [screen, setScreen] = useState("loading"); // loading | login | editor | error
  const [settings, setSettings] = useState(null);
  const [catalog, setCatalog] = useState([]);
  const [tab, setTab] = useState("profiles");
  const [dirty, setDirty] = useState(false);
  const [busy, setBusy] = useState(false);
  const [message, setMessage] = useState("");

  async function load() {
    try {
      const [current, pids] = await Promise.all([api("/api/settings"), api("/api/pids")]);
      setSettings(current);
      setCatalog(pids);
      setDirty(false);
      setScreen("editor");
    } catch (error) {
      setMessage(error.status === 401 ? "" : error.message);
      setScreen(error.status === 401 ? "login" : "error");
    }
  }

  useEffect(() => { load(); }, []);

  // не потерять неопубликованные правки при закрытии вкладки
  useEffect(() => {
    if (!dirty) return undefined;
    const warn = (event) => event.preventDefault();
    window.addEventListener("beforeunload", warn);
    return () => window.removeEventListener("beforeunload", warn);
  }, [dirty]);

  async function login(event) {
    event.preventDefault();
    try {
      await api("/api/login", { password: new FormData(event.target).get("password") });
      setMessage("");
      // после повторного входа несохранённые правки остаются на месте
      if (dirty) setScreen("editor"); else await load();
    } catch (error) {
      setMessage(error.message);
    }
  }

  async function publish() {
    setBusy(true);
    setMessage("публикую…");
    try {
      const { revision } = await api("/api/publish", settings);
      setSettings({ ...settings, revision });
      setDirty(false);
      setMessage(`опубликовано, ревизия ${revision}`);
    } catch (error) {
      setMessage(error.message);
      if (error.status === 401) setScreen("login");
    } finally {
      setBusy(false);
    }
  }

  function change(next) {
    setSettings(next);
    setDirty(true);
    setMessage("");
  }

  return (
    <main>
      <h1>Gauge BMW</h1>
      {screen === "loading" && <p role="status">загружаю…</p>}
      {screen === "login" && (
        <form onSubmit={login}>
          <label>Пароль <input type="password" name="password" autoComplete="current-password" required /></label>{" "}
          <button>Войти</button>
        </form>
      )}
      {screen === "editor" && (
        <>
          <p>
            <button aria-pressed={tab === "profiles"} onClick={() => setTab("profiles")}>Профили</button>{" "}
            <button aria-pressed={tab === "pids"} onClick={() => setTab("pids")}>Параметры</button>{" "}
            <button aria-pressed={tab === "log"} onClick={() => setTab("log")}>Журнал</button>{" "}
            <button onClick={publish} disabled={busy || !dirty}>Опубликовать</button>{" "}
            ревизия {settings.revision}{dirty ? ", есть неопубликованные правки" : ""}
          </p>
          <fieldset disabled={busy} style={{ border: 0, padding: 0 }}>
            {tab === "profiles" && <Profiles settings={settings} catalog={catalog} onChange={change} />}
            {tab === "pids" && <Pids settings={settings} catalog={catalog} onChange={change} />}
            {tab === "log" && <Log settings={settings} catalog={catalog} onChange={change} />}
          </fieldset>
        </>
      )}
      <p role="alert" style={{ whiteSpace: "pre-line" }}>{message}</p>
    </main>
  );
}
