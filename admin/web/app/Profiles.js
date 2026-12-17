import { useState } from "react";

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

  const options = [
    ...catalog.filter((row) => !settings.pids?.[row.pid]),
    ...Object.entries(settings.pids || {}).filter(([, item]) => !item.disabled).map(([pid, item]) => ({ ...item, pid })),
  ].sort((a, b) => a.pid.localeCompare(b.pid));
  // PID отключили или удалили, а на странице он остался: показываем, а не "пусто"
  const missing = shown.filter((pid) => !options.some((row) => row.pid === pid))
    .map((pid) => ({ pid, label: "?", description: "отключён или удалён, выберите другой" }));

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
    <div style={{ display: "flex", flexWrap: "wrap", gap: 32 }}>
      <section>
        <h2>Профили</h2>
        {profiles.map((item, i) => (
          <div key={i}>
            <button aria-pressed={i === p} onClick={() => { setProfileIndex(i); setPageIndex(0); }}>
              {item.name || "(без имени)"}
            </button>
          </div>
        ))}
        <p>
          <button disabled={profiles.length >= MAX_PROFILES}
            onClick={() => { setProfiles([...profiles, { name: "NEW", pages: [newPage()] }]); setProfileIndex(profiles.length); setPageIndex(0); }}>
            Добавить профиль
          </button>
        </p>
      </section>

      <section>
        <h2>
          <input aria-label="Название профиля" maxLength={15} value={profile.name}
            onChange={(e) => setProfile({ ...profile, name: e.target.value })} />
        </h2>
        <button disabled={profiles.length === 1}
          onClick={() => window.confirm(`Удалить профиль ${profile.name}?`) && setProfiles(removeAt(profiles, p))}>
          Удалить профиль
        </button>
        <ol>
          {profile.pages.map((item, i) => (
            <li key={i}>
              <button aria-pressed={i === n} onClick={() => setPageIndex(i)}>{item.label || "(без названия)"}</button>{" "}
              <button aria-label="Выше" disabled={i === 0}
                onClick={() => { setProfile({ ...profile, pages: move(profile.pages, i, i - 1) }); setPageIndex(i - 1); }}>↑</button>
              <button aria-label="Ниже" disabled={i === profile.pages.length - 1}
                onClick={() => { setProfile({ ...profile, pages: move(profile.pages, i, i + 1) }); setPageIndex(i + 1); }}>↓</button>
            </li>
          ))}
        </ol>
        <button disabled={profile.pages.length >= MAX_PAGES}
          onClick={() => { setProfile({ ...profile, pages: [...profile.pages, newPage()] }); setPageIndex(profile.pages.length); }}>
          Добавить страницу
        </button>
      </section>

      <section>
        <h2>Страница</h2>
        <p>
          <label>Название <input maxLength={31} value={page.label}
            onChange={(e) => setPage({ ...page, label: e.target.value })} /></label>
        </p>
        {SLOTS.map((slot) => {
          const pid = shown[slot] || "";
          return (
            <p key={slot}>
              <label>{slot + 1}. <select value={pid} onChange={(e) => setSlot(slot, e.target.value)}
                style={{ maxWidth: 360 }} disabled={slot > shown.length}>
                <option value="">— пусто —</option>
                {[...missing, ...options].map((row) => (
                  <option key={row.pid} value={row.pid} disabled={row.pid !== pid && shown.includes(row.pid)}>
                    {row.label} · {row.pid} · {row.description}
                  </option>
                ))}
              </select></label>{" "}
              {pid && (
                <label><input type="checkbox" checked={!page.hideLabels?.includes(pid)}
                  onChange={(e) => toggleLabel(pid, e.target.checked)} /> подпись</label>
              )}
            </p>
          );
        })}
        <button disabled={profile.pages.length === 1}
          onClick={() => window.confirm(`Удалить страницу ${page.label}?`) && setProfile({ ...profile, pages: removeAt(profile.pages, n) })}>
          Удалить страницу
        </button>
      </section>
    </div>
  );
}
