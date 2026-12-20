import { useState } from "react";
import Add from "@mui/icons-material/Add";
import ArrowDownward from "@mui/icons-material/ArrowDownward";
import ArrowUpward from "@mui/icons-material/ArrowUpward";
import Delete from "@mui/icons-material/Delete";
import Box from "@mui/material/Box";
import Button from "@mui/material/Button";
import Card from "@mui/material/Card";
import CardContent from "@mui/material/CardContent";
import Checkbox from "@mui/material/Checkbox";
import Chip from "@mui/material/Chip";
import FormControlLabel from "@mui/material/FormControlLabel";
import IconButton from "@mui/material/IconButton";
import List from "@mui/material/List";
import ListItem from "@mui/material/ListItem";
import ListItemButton from "@mui/material/ListItemButton";
import ListItemText from "@mui/material/ListItemText";
import Stack from "@mui/material/Stack";
import TextField from "@mui/material/TextField";
import Typography from "@mui/material/Typography";
import PidPicker, { pidOptions } from "./PidPicker";

// пределы те же, что проверяют сервер и прибор
const MAX_PROFILES = 4;
const MAX_PAGES = 12;
const SLOTS = [0, 1, 2, 3];
const DEFAULT_PID = "4807";

const newPage = () => ({ label: "NEW PAGE", pids: [DEFAULT_PID] });
const replaceAt = (list, index, item) => list.map((old, i) => (i === index ? item : old));
const removeAt = (list, index) => list.filter((_, i) => i !== index);
function move(list, from, to) {
  if (to < 0 || to >= list.length) return list;
  const rest = removeAt(list, from);
  return [...rest.slice(0, to), list[from], ...rest.slice(to)];
}

export default function Profiles({ settings, catalog, onChange }) {
  const [profileIndex, setProfileIndex] = useState(0);
  const [pageIndex, setPageIndex] = useState(0);
  const { profiles } = settings;
  const p = Math.min(profileIndex, profiles.length - 1);
  const profile = profiles[p];
  const n = Math.min(pageIndex, profile.pages.length - 1);
  const page = profile.pages[n];
  const shown = page.show || page.pids; // порядок на экране

  const options = pidOptions(settings, catalog);

  const setProfiles = (next) => onChange({ ...settings, profiles: next });
  const setProfile = (next) => setProfiles(replaceAt(profiles, p, next));
  const setPage = (next) => setProfile({ ...profile, pages: replaceAt(profile.pages, n, next) });

  function setSlot(slot, pid) {
    const next = SLOTS.map((i) => (i === slot ? pid : shown[i] || "")).filter(Boolean);
    if (next.length === 0) return; // на странице должно остаться хотя бы одно значение
    // порядок опроса сохраняется: замена встаёт на место старого PID
    const old = shown[slot];
    const pids = page.pids.map((id) => (id === old ? pid : id)).filter(Boolean);
    if (!old && pid) pids.push(pid);
    const { show, hideLabels, ...rest } = page;
    const hidden = (hideLabels || []).filter((id) => next.includes(id));
    setPage({
      ...rest, pids,
      ...(pids.join() !== next.join() ? { show: next } : {}),
      ...(hidden.length ? { hideLabels: hidden } : {}),
    });
  }

  function toggleLabel(pid, visible) {
    const { hideLabels = [], ...rest } = page;
    const hidden = visible ? hideLabels.filter((id) => id !== pid) : [...hideLabels, pid];
    setPage({ ...rest, ...(hidden.length ? { hideLabels: hidden } : {}) });
  }

  return (
    <Box sx={{ display: "grid", gap: 2, gridTemplateColumns: { xs: "1fr", md: "minmax(260px, 340px) 1fr" }, alignItems: "start" }}>
      <Card variant="outlined">
        <CardContent>
          <Typography variant="h6" gutterBottom>Профили</Typography>
          <Stack direction="row" useFlexGap spacing={1} sx={{ flexWrap: "wrap", mb: 2 }}>
            {profiles.map((item, i) => (
              <Chip key={i} label={item.name || "(без имени)"} color={i === p ? "primary" : "default"}
                variant={i === p ? "filled" : "outlined"} onClick={() => { setProfileIndex(i); setPageIndex(0); }} />
            ))}
            <Chip icon={<Add />} label="Добавить" variant="outlined" disabled={profiles.length >= MAX_PROFILES}
              onClick={() => { setProfiles([...profiles, { name: "NEW", pages: [newPage()] }]); setProfileIndex(profiles.length); setPageIndex(0); }} />
          </Stack>

          <Stack direction="row" spacing={1} sx={{ alignItems: "center" }}>
            <TextField label="Название профиля" value={profile.name} slotProps={{ htmlInput: { maxLength: 15 } }}
              onChange={(e) => setProfile({ ...profile, name: e.target.value })} />
            <IconButton aria-label="Удалить профиль" color="error" disabled={profiles.length === 1}
              onClick={() => window.confirm(`Удалить профиль ${profile.name}?`) && setProfiles(removeAt(profiles, p))}>
              <Delete />
            </IconButton>
          </Stack>

          <Typography variant="subtitle2" sx={{ mt: 2 }}>Страницы</Typography>
          <List dense disablePadding>
            {profile.pages.map((item, i) => (
              <ListItem key={i} disableGutters disablePadding secondaryAction={
                <>
                  <IconButton size="small" aria-label="Выше" disabled={i === 0}
                    onClick={() => { setProfile({ ...profile, pages: move(profile.pages, i, i - 1) }); setPageIndex(i - 1); }}>
                    <ArrowUpward fontSize="small" />
                  </IconButton>
                  <IconButton size="small" aria-label="Ниже" disabled={i === profile.pages.length - 1}
                    onClick={() => { setProfile({ ...profile, pages: move(profile.pages, i, i + 1) }); setPageIndex(i + 1); }}>
                    <ArrowDownward fontSize="small" />
                  </IconButton>
                </>
              }>
                <ListItemButton selected={i === n} onClick={() => setPageIndex(i)} sx={{ borderRadius: 1, pr: 11 }}>
                  <ListItemText primary={item.label || "(без названия)"} />
                </ListItemButton>
              </ListItem>
            ))}
          </List>
          <Button startIcon={<Add />} sx={{ mt: 1 }} disabled={profile.pages.length >= MAX_PAGES}
            onClick={() => { setProfile({ ...profile, pages: [...profile.pages, newPage()] }); setPageIndex(profile.pages.length); }}>
            Добавить страницу
          </Button>
        </CardContent>
      </Card>

      <Card variant="outlined">
        <CardContent>
          <Stack spacing={2}>
            <Typography variant="h6">Страница</Typography>
            <TextField label="Название" value={page.label} slotProps={{ htmlInput: { maxLength: 31 } }}
              onChange={(e) => setPage({ ...page, label: e.target.value })} />
            {SLOTS.map((slot) => {
              const pid = shown[slot] || "";
              return (
                <Stack key={slot} direction={{ xs: "column", sm: "row" }} spacing={1} sx={{ alignItems: { sm: "center" } }}>
                  <PidPicker label={`Значение ${slot + 1}`} value={pid} options={options} taken={shown} clearable
                    disabled={slot > shown.length} onChange={(next) => setSlot(slot, next)} />
                  {pid && (
                    <FormControlLabel sx={{ flexShrink: 0, mr: 0 }} label="подпись"
                      control={<Checkbox checked={!page.hideLabels?.includes(pid)} onChange={(e) => toggleLabel(pid, e.target.checked)} />} />
                  )}
                </Stack>
              );
            })}
            <div>
              <Button color="error" startIcon={<Delete />} disabled={profile.pages.length === 1}
                onClick={() => window.confirm(`Удалить страницу ${page.label}?`) && setProfile({ ...profile, pages: removeAt(profile.pages, n) })}>
                Удалить страницу
              </Button>
            </div>
          </Stack>
        </CardContent>
      </Card>
    </Box>
  );
}
