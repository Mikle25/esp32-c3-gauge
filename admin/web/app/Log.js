import Add from "@mui/icons-material/Add";
import Delete from "@mui/icons-material/Delete";
import Alert from "@mui/material/Alert";
import Button from "@mui/material/Button";
import Card from "@mui/material/Card";
import CardContent from "@mui/material/CardContent";
import IconButton from "@mui/material/IconButton";
import Stack from "@mui/material/Stack";
import TextField from "@mui/material/TextField";
import Typography from "@mui/material/Typography";
import PidPicker, { pidOptions } from "./PidPicker";

// пределы те же, что проверяют сервер и прибор
const MAX_LOG_PIDS = 8;
const MS_PER_REQUEST = 250; // расчёт: запрос к машине несёт 2 PID
const MIN_INTERVAL_MS = 200;
const MAX_INTERVAL_MS = 60000;
const DEFAULT_PID = "4807";

// запросов на цикл записи плюс один, который остаётся тревогам
export const minInterval = (count) => Math.max(MIN_INTERVAL_MS, (Math.ceil(count / 2) + 1) * MS_PER_REQUEST);

export default function Log({ settings, catalog, onChange }) {
  const { pids, intervalMs } = settings.log;
  const options = pidOptions(settings, catalog);
  const floor = minInterval(pids.length);
  const set = (log) => onChange({ ...settings, log: { ...settings.log, ...log } });
  const add = () => set({ pids: [...pids, options.find((row) => !row.absent && !pids.includes(row.pid) && row.pid !== DEFAULT_PID)?.pid ?? DEFAULT_PID] });

  return (
    <Card variant="outlined">
      <CardContent>
        <Stack spacing={2} sx={{ maxWidth: 640 }}>
          <Typography variant="h6">Что писать по RECORD</Typography>
          <Typography color="text.secondary">
            Запись включается в меню прибора. Не больше {MAX_LOG_PIDS} параметров.
          </Typography>
          {pids.map((pid, i) => (
            <Stack key={i} direction="row" spacing={1} sx={{ alignItems: "center" }}>
              <PidPicker label={`Параметр ${i + 1}`} value={pid} options={options} taken={pids}
                onChange={(next) => set({ pids: pids.map((old, k) => (k === i ? next : old)) })} />
              <IconButton aria-label="Убрать" disabled={pids.length === 1} onClick={() => set({ pids: pids.filter((_, k) => k !== i) })}>
                <Delete />
              </IconButton>
            </Stack>
          ))}
          <div>
            <Button startIcon={<Add />} disabled={pids.length >= MAX_LOG_PIDS} onClick={add}>Добавить параметр</Button>
          </div>
          <TextField type="number" label="Строка раз в, мс" value={intervalMs}
            slotProps={{ htmlInput: { min: floor, max: MAX_INTERVAL_MS, step: 50 } }}
            onChange={(e) => set({ intervalMs: Number(e.target.value) })} sx={{ maxWidth: 240 }} />
          <Alert severity="info">
            Для {pids.length} параметров быстрее чем раз в {floor} мс не получится: прибор читает по 2 параметра за запрос.
            Если машина отвечает медленнее, в таблице появятся пустые ячейки.
          </Alert>
        </Stack>
      </CardContent>
    </Card>
  );
}
