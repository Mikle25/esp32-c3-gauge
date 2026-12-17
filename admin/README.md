# Админка

`web/` — интерфейс (Next.js), `api/` — сервер (Python, FastAPI). План: `.claude/work/web-admin/plan.md`.

## Настроить на Vercel (один раз)
1. Import репозитория → Root Directory: `admin`.
2. Storage → Create → **Blob**, доступ **Private**, подключить к проекту.
3. Settings → Environment Variables:
   - `ADMIN_PASSWORD` — пароль входа, от 12 знаков; берите длинный случайный, он защищает от подбора;
   - `DEVICE_KEY` — ключ устройства, от 24 знаков (`openssl rand -hex 24`).
4. Deployments → Redeploy.
5. Желательно: Firewall → правило с ограничением частоты запросов на `/api/login`.

Выход из админки не отзывает уже выданный вход: чтобы отозвать все, смените пароль или ключ.

Пароль и ключ не должны попадать в репозиторий и в чат.

## Локально (из папки admin)
```bash
cd api && ADMIN_PASSWORD=local-dev-password DEVICE_KEY=local-dev-device-key-000000 uv run --with-requirements requirements.txt --with uvicorn uvicorn main:app --port 8000
```
```bash
cd web && npm install && npm run dev
```
Настройки лежат в `api/.data/`. Тест сервера:
```bash
cd api && uv run --with-requirements requirements.txt --with httpx --with pytest pytest
```

## Имитатор устройства (из корня репозитория)
```bash
read -rs DEVICE_KEY && export DEVICE_KEY && python3 tools/device_emulator.py https://адрес-админки
```

`api/pids.csv` и `api/factory.json` — копии из прошивки, их обновляет `python3 tools/gen_pids.py`.
