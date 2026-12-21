import Autocomplete from "@mui/material/Autocomplete";
import TextField from "@mui/material/TextField";

// Список PID для выбора: каталог без правок плюс ваши правки (отключённые не предлагаем)
export function pidOptions(settings, catalog) {
  return [
    ...catalog.filter((row) => !settings.pids?.[row.pid]),
    ...Object.entries(settings.pids || {}).filter(([, item]) => !item.disabled).map(([pid, item]) => ({ ...item, pid })),
  ].sort((a, b) => a.pid.localeCompare(b.pid));
}

const title = (row) => `${row.label} · ${row.pid} · ${row.description}${row.absent ? " (нет у мотора)" : ""}`;

// Выбор PID с поиском. value — "4807" или "" (пусто); taken — PID, которые уже выбраны в других местах.
// PID, который отключили или удалили, а в настройках он остался, показываем, а не "пусто".
export default function PidPicker({ label, value, options, taken = [], clearable = false, disabled = false, onChange }) {
  const offered = options.filter((row) => !row.absent || row.pid === value);
  const all = value && !offered.some((row) => row.pid === value)
    ? [{ pid: value, label: "?", description: "отключён или удалён, выберите другой" }, ...offered]
    : offered;
  return (
    <Autocomplete
      options={all}
      value={all.find((row) => row.pid === value) || null}
      disableClearable={!clearable}
      disabled={disabled}
      autoHighlight
      sx={{ flex: 1, minWidth: 0, width: "100%" }}
      getOptionLabel={title}
      isOptionEqualToValue={(a, b) => a.pid === b.pid}
      getOptionDisabled={(row) => row.pid !== value && taken.includes(row.pid)}
      onChange={(_, row) => onChange(row ? row.pid : "")}
      renderInput={(params) => <TextField {...params} label={label} size="small" />}
      noOptionsText="Ничего не найдено"
    />
  );
}
