import { useState } from "react";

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
    <form onSubmit={save}>
      <h3>PID {pid}</h3>
      {TEXT_FIELDS.map(([name, title, max]) => (
        <p key={name}><label>{title} <input maxLength={max} value={form[name]} onChange={(e) => set(name, e.target.value)} /></label></p>
      ))}
      <p><label>Тип данных <select value={form.data_type} disabled={fromTable} onChange={(e) => set("data_type", e.target.value)}>
        {DATA_TYPES.map((type) => <option key={type}>{type}</option>)}
      </select></label></p>
      {NUMBER_FIELDS.map(([name, title]) => (
        <p key={name}><label>{title} <input type="number" step="any" required value={form[name]} onChange={(e) => set(name, e.target.value)} /></label></p>
      ))}
      <p><label><input type="checkbox" checked={Boolean(form.checked)} onChange={(e) => set("checked", e.target.checked)} /> проверен на машине</label></p>
      <p><label><input type="checkbox" checked={Boolean(form.disabled)} onChange={(e) => set("disabled", e.target.checked)} /> отключён</label></p>
      <button>Сохранить правку</button>{" "}
      <button type="button" onClick={onCancel}>Отмена</button>
    </form>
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
    <div style={{ display: "flex", flexWrap: "wrap", gap: 32 }}>
      <section>
        <p>Правки прибор получит при следующем SYNC. Не больше 24 параметров.</p>
        <p><label>Поиск <input type="search" value={query} onChange={(e) => setQuery(e.target.value)} placeholder="номер, подпись или описание" /></label></p>
        <form onSubmit={(e) => { e.preventDefault(); setSelected(newPid.toUpperCase()); setNewPid(""); }}>
          <label>Новый PID <input value={newPid} onChange={(e) => setNewPid(e.target.value)} pattern="[0-9A-Fa-f]{4}" required size={6} /></label>{" "}
          <button>Открыть</button>
        </form>
        <p>{needle ? `найдено: ${found.length}` : "ниже ваши правки; остальное — через поиск"}</p>
        <ul>
          {found.slice(0, LIMIT).map((row) => (
            <li key={row.pid}>
              <button onClick={() => setSelected(row.pid)}>{row.pid} · {row.label}</button> {row.description}
              {row.disabled ? " (отключён)" : ""}
              {overrides[row.pid] && (
                <> <button onClick={() => reset(row.pid)}>{inCatalog.has(row.pid) ? "Вернуть как в таблице" : "Удалить"}</button></>
              )}
            </li>
          ))}
        </ul>
      </section>
      {selected && <Editor key={selected} pid={selected} record={current} fromTable={inCatalog.has(selected)} onSave={save} onCancel={() => setSelected("")} />}
    </div>
  );
}
