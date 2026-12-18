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
  const options = [
    ...catalog.filter((row) => !settings.pids?.[row.pid]),
    ...Object.entries(settings.pids || {}).filter(([, item]) => !item.disabled).map(([pid, item]) => ({ ...item, pid })),
  ].sort((a, b) => a.pid.localeCompare(b.pid));
  const missing = pids.filter((pid) => !options.some((row) => row.pid === pid)).map((pid) => ({ pid, label: "?", description: "отключён или удалён, выберите другой" }));
  const floor = minInterval(pids.length);
  const set = (log) => onChange({ ...settings, log: { ...settings.log, ...log } });

  return (
    <section>
      <h2>Что писать по RECORD</h2>
      <p>Запись включается в меню прибора. Не больше {MAX_LOG_PIDS} параметров.</p>
      {pids.map((pid, i) => (
        <p key={i}>
          <select value={pid} onChange={(e) => set({ pids: pids.map((old, k) => (k === i ? e.target.value : old)) })} style={{ maxWidth: 360 }}>
            {[...missing, ...options].map((row) => (
              <option key={row.pid} value={row.pid} disabled={row.pid !== pid && pids.includes(row.pid)}>
                {row.label} · {row.pid} · {row.description}
              </option>
            ))}
          </select>{" "}
          <button disabled={pids.length === 1} onClick={() => set({ pids: pids.filter((_, k) => k !== i) })}>Убрать</button>
        </p>
      ))}
      <button disabled={pids.length >= MAX_LOG_PIDS}
        onClick={() => set({ pids: [...pids, options.find((row) => !pids.includes(row.pid) && row.pid !== DEFAULT_PID)?.pid ?? DEFAULT_PID] })}>
        Добавить параметр
      </button>
      <p>
        <label>Строка раз в{" "}
          <input type="number" min={floor} max={MAX_INTERVAL_MS} step={50} value={intervalMs}
            onChange={(e) => set({ intervalMs: Number(e.target.value) })} /> мс
        </label>
      </p>
      <p>
        Для {pids.length} параметров быстрее чем раз в {floor} мс не получится: прибор читает по 2 параметра за запрос.
        Если машина отвечает медленнее, в таблице появятся пустые ячейки.
      </p>
    </section>
  );
}
