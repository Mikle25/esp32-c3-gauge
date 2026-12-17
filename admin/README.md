# Админка

`web/` — интерфейс (Next.js), `api/` — сервер (Python, FastAPI). План: `.claude/work/web-admin/plan.md`.

## Локально (из папки admin)
```bash
cd api && uv run --with fastapi --with uvicorn uvicorn main:app --port 8000
```
```bash
cd web && npm install && npm run dev
```
Тест сервера: `cd api && uv run --with fastapi --with httpx --with pytest pytest`

## Vercel
Import репозитория → Root Directory: `admin` → ветка с этим кодом.
