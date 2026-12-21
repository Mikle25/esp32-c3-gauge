import { useState } from "react";
import Box from "@mui/material/Box";
import Button from "@mui/material/Button";
import Card from "@mui/material/Card";
import CardContent from "@mui/material/CardContent";
import Checkbox from "@mui/material/Checkbox";
import FormControlLabel from "@mui/material/FormControlLabel";
import List from "@mui/material/List";
import ListItem from "@mui/material/ListItem";
import ListItemButton from "@mui/material/ListItemButton";
import ListItemText from "@mui/material/ListItemText";
import MenuItem from "@mui/material/MenuItem";
import Stack from "@mui/material/Stack";
import TextField from "@mui/material/TextField";
import Typography from "@mui/material/Typography";

const DATA_TYPES = ["BITFIELD", "unsigned char", "signed char", "unsigned int",
  "signed int", "unsigned long", "signed long"];
const TEXT_FIELDS = [["label", "Подпись", 5], ["units", "Единицы", 10], ["description", "Описание", 120]];
const NUMBER_FIELDS = [["multiply", "Умножить на"], ["divide", "Разделить на"], ["add", "Прибавить"], ["decimals", "Знаков после точки"]];
const LIMIT = 50;

const blank = { label: "NEW", units: "", description: "", data_type: "unsigned int", multiply: 1, divide: 1, add: 0, decimals: 1 };

function Editor({ pid, record, fromTable, onSave, onCancel }) {
  // в нескольких строках таблицы единицы с испорченными символами, а экран понимает только латиницу
  const [form, setForm] = useState(() => ({ ...record, units: (record.units || "").replace("Âµ", "u").replace("Â²", "^2") }));
  const set = (name, value) => setForm({ ...form, [name]: value });

  function save(event) {
    event.preventDefault();
    const numbers = Object.fromEntries(NUMBER_FIELDS.map(([name]) => [name, Number(form[name])]));
    onSave({
      label: form.label, units: form.units, description: form.description, data_type: form.data_type,
      ...numbers, disabled: Boolean(form.disabled), checked: Boolean(form.checked),
    });
  }

  return (
    <Card variant="outlined" component="form" onSubmit={save}>
      <CardContent>
        <Stack spacing={2}>
          <Typography variant="h6">PID {pid}</Typography>
          {TEXT_FIELDS.map(([name, title, max]) => (
            <TextField key={name} label={title} value={form[name]} slotProps={{ htmlInput: { maxLength: max } }}
              onChange={(e) => set(name, e.target.value)} />
          ))}
          <TextField select label="Тип данных" value={form.data_type} disabled={fromTable}
            onChange={(e) => set("data_type", e.target.value)}>
            {DATA_TYPES.map((type) => <MenuItem key={type} value={type}>{type}</MenuItem>)}
          </TextField>
          <Box sx={{ display: "grid", gap: 2, gridTemplateColumns: { xs: "1fr 1fr", sm: "repeat(4, 1fr)" } }}>
            {NUMBER_FIELDS.map(([name, title]) => (
              <TextField key={name} type="number" label={title} required value={form[name]}
                slotProps={{ htmlInput: { step: "any" } }} onChange={(e) => set(name, e.target.value)} />
            ))}
          </Box>
          <Stack>
            <FormControlLabel label="проверен на машине"
              control={<Checkbox checked={Boolean(form.checked)} onChange={(e) => set("checked", e.target.checked)} />} />
            <FormControlLabel label="отключён"
              control={<Checkbox checked={Boolean(form.disabled)} onChange={(e) => set("disabled", e.target.checked)} />} />
          </Stack>
          <Stack direction="row" spacing={1}>
            <Button type="submit" variant="contained">Сохранить правку</Button>
            <Button onClick={onCancel}>Отмена</Button>
          </Stack>
        </Stack>
      </CardContent>
    </Card>
  );
}

export default function Pids({ settings, catalog, onChange }) {
  const [query, setQuery] = useState("");
  const [selected, setSelected] = useState("");
  const [newPid, setNewPid] = useState("");
  const overrides = settings.pids || {};
  const inCatalog = new Set(catalog.map((row) => row.pid));
  const rows = [...catalog.filter((row) => !overrides[row.pid]), ...Object.entries(overrides).map(([pid, item]) => ({ ...item, pid }))]
    .sort((a, b) => a.pid.localeCompare(b.pid));
  const needle = query.trim().toLowerCase();
  const found = rows.filter((row) => `${row.pid} ${row.label} ${row.description}`.toLowerCase().includes(needle)
    && (needle || overrides[row.pid]));
  const current = overrides[selected] || catalog.find((row) => row.pid === selected) || blank;

  function save(record) {
    onChange({ ...settings, pids: { ...overrides, [selected]: record } });
    setSelected("");
  }

  function reset(pid) {
    const { [pid]: removed, ...rest } = overrides;
    onChange({ ...settings, pids: rest });
  }

  return (
    <Box sx={{ display: "grid", gap: 2, gridTemplateColumns: { xs: "1fr", md: selected ? "1fr 1fr" : "1fr" }, alignItems: "start" }}>
      <Card variant="outlined">
        <CardContent>
          <Stack spacing={2}>
            <Typography color="text.secondary">Правки прибор получит при следующем SYNC. Не больше 40 параметров, считая описания из каталога мотора.</Typography>
            <TextField type="search" label="Поиск" value={query} placeholder="номер, подпись или описание"
              onChange={(e) => setQuery(e.target.value)} />
            <Stack component="form" direction="row" spacing={1}
              onSubmit={(e) => { e.preventDefault(); setSelected(newPid.toUpperCase()); setNewPid(""); }}>
              <TextField label="Новый PID" value={newPid} required onChange={(e) => setNewPid(e.target.value)}
                slotProps={{ htmlInput: { pattern: "[0-9A-Fa-f]{4}", maxLength: 4 } }} sx={{ maxWidth: 160 }} />
              <Button type="submit" variant="outlined">Открыть</Button>
            </Stack>
            <Typography variant="body2" color="text.secondary">
              {needle ? `найдено: ${found.length}` : "ниже ваши правки; остальное — через поиск"}
            </Typography>
            <List disablePadding>
              {found.slice(0, LIMIT).map((row) => (
                <ListItem key={row.pid} disableGutters divider secondaryAction={overrides[row.pid] && (
                  <Button size="small" onClick={() => reset(row.pid)}>{inCatalog.has(row.pid) ? "Вернуть" : "Удалить"}</Button>
                )}>
                  <ListItemButton selected={row.pid === selected} onClick={() => setSelected(row.pid)} sx={{ pr: overrides[row.pid] ? 11 : 2 }}>
                    <ListItemText primary={`${row.pid} · ${row.label}${row.disabled ? " (отключён)" : ""}`} secondary={row.description} />
                  </ListItemButton>
                </ListItem>
              ))}
            </List>
          </Stack>
        </CardContent>
      </Card>
      {selected && <Editor key={selected} pid={selected} record={current} fromTable={inCatalog.has(selected)} onSave={save} onCancel={() => setSelected("")} />}
    </Box>
  );
}
