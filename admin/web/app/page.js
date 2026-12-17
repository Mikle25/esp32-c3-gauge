"use client";

import { useEffect, useState } from "react";

export default function Home() {
  const [status, setStatus] = useState("проверяю…");

  useEffect(() => {
    fetch("/api/health")
      .then((r) => (r.ok ? r.json() : Promise.reject(new Error(`HTTP ${r.status}`))))
      .then(() => setStatus("сервер отвечает"))
      .catch((e) => setStatus(`сервер недоступен (${e.message})`));
  }, []);

  return (
    <main>
      <h1>Gauge BMW</h1>
      <p role="status">{status}</p>
    </main>
  );
}
