"use client";

import { useEffect, useState } from "react";
import Publish from "@mui/icons-material/Publish";
import Alert from "@mui/material/Alert";
import AppBar from "@mui/material/AppBar";
import Box from "@mui/material/Box";
import Button from "@mui/material/Button";
import Card from "@mui/material/Card";
import CardContent from "@mui/material/CardContent";
import Chip from "@mui/material/Chip";
import CircularProgress from "@mui/material/CircularProgress";
import Container from "@mui/material/Container";
import Stack from "@mui/material/Stack";
import Tab from "@mui/material/Tab";
import Tabs from "@mui/material/Tabs";
import TextField from "@mui/material/TextField";
import Toolbar from "@mui/material/Toolbar";
import Typography from "@mui/material/Typography";
import { api } from "./api";
import Engine from "./Engine";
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

  const status = dirty ? "есть неопубликованные правки" : "всё опубликовано";
  return (
    <>
      <AppBar position="sticky" color="default" elevation={1}>
        <Toolbar sx={{ gap: 1 }}>
          <Typography variant="h6" component="h1" sx={{ flexGrow: 1 }}>Gauge BMW</Typography>
          {screen === "editor" && (
            <>
              <Chip size="small" color={dirty ? "warning" : "default"} label={`ревизия ${settings.revision}`}
                sx={{ display: { xs: "none", sm: "inline-flex" } }} />
              <Button variant="contained" startIcon={<Publish />} onClick={publish} disabled={busy || !dirty}>
                Опубликовать
              </Button>
            </>
          )}
        </Toolbar>
        {screen === "editor" && (
          <Tabs value={tab} onChange={(_, value) => setTab(value)} variant="fullWidth" aria-label="Разделы">
            <Tab value="profiles" label="Профили" />
            <Tab value="pids" label="Параметры" />
            <Tab value="log" label="Журнал" />
            <Tab value="engine" label="Ошибки" />
          </Tabs>
        )}
      </AppBar>

      <Container maxWidth="lg" component="main" sx={{ py: 3 }}>
        {screen === "loading" && <Box sx={{ textAlign: "center", py: 8 }} role="status"><CircularProgress /></Box>}

        {screen === "login" && (
          <Card variant="outlined" component="form" onSubmit={login} sx={{ maxWidth: 400, mx: "auto", mt: 4 }}>
            <CardContent>
              <Stack spacing={2}>
                <Typography variant="h6">Вход</Typography>
                <TextField type="password" name="password" label="Пароль" autoComplete="current-password" required autoFocus />
                <Button type="submit" variant="contained">Войти</Button>
              </Stack>
            </CardContent>
          </Card>
        )}

        {screen === "editor" && (
          <Stack spacing={2}>
            <Typography variant="body2" color="text.secondary" sx={{ display: { sm: "none" } }}>
              ревизия {settings.revision}, {status}
            </Typography>
            <Box component="fieldset" disabled={busy} sx={{ border: 0, p: 0, m: 0, minWidth: 0 }}>
              {tab === "profiles" && <Profiles settings={settings} catalog={catalog} onChange={change} />}
              {tab === "pids" && <Pids settings={settings} catalog={catalog} onChange={change} />}
              {tab === "log" && <Log settings={settings} catalog={catalog} onChange={change} />}
              {tab === "engine" && <Engine onUploaded={async () => setCatalog(await api("/api/pids"))} />}
            </Box>
          </Stack>
        )}

        {message && (
          <Alert severity={/^(публикую|опубликовано)/.test(message) ? "success" : "error"}
            sx={{ mt: 2, whiteSpace: "pre-line" }} role="alert">{message}</Alert>
        )}
      </Container>
    </>
  );
}
