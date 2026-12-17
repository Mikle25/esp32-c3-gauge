// Ошибка с кодом ответа и понятным текстом (FastAPI кладёт причину в detail)
export async function api(path, body) {
  const response = await fetch(path, body === undefined ? undefined : {
    method: "POST",
    headers: { "Content-Type": "application/json" },
    body: JSON.stringify(body),
  });
  const data = await response.json().catch(() => ({}));
  if (response.ok) return data;
  const detail = Array.isArray(data.detail)
    ? data.detail.map((d) => `${d.loc.slice(1).join(" → ")}: ${d.msg}`).join("\n")
    : data.detail;
  throw Object.assign(new Error(detail || `HTTP ${response.status}`), { status: response.status });
}
