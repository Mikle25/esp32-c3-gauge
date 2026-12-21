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

## Google Sheets (журналы записи)
Прибор отправляет журнал на сервер, сервер делает копию в Blob и кладёт строки в таблицу отдельным листом.
Без этих переменных журнал просто сохраняется в Blob.
1. Создать пустую таблицу Google Sheets → Расширения → Apps Script → вставить [apps_script.js](apps_script.js).
2. Project Settings → Script properties → `TOKEN` = длинная случайная строка (`openssl rand -hex 24`).
3. Deploy → New deployment → тип Web app, Execute as: Me, Who has access: Anyone. Скопировать адрес `.../exec`.
4. Vercel → Environment Variables: `SHEETS_URL` = адрес из п. 3, `SHEETS_TOKEN` = тот же `TOKEN`. Redeploy.
Любой, кто знает адрес и токен, может писать в таблицу: токен не публиковать. Сервер ждёт ответ таблицы до 25 с.

## Параметры и ошибки вашего мотора
Каталог параметров и словарь ошибок берутся из базы [bmw-unified-db](https://github.com/gediz/bmw-unified-db)
(файл `bmw.sqlite.gz` из релизов, распаковать). Данные принадлежат BMW: в репозиторий не добавлять.
```bash
python3 tools/import_engine_data.py путь/к/bmw.sqlite mevd1724
```
Получатся `.data/engine/mevd1724/catalog.json` и `dtc.txt` (папка не в git). Загрузить их в админке:
вкладка «Ошибки» → «Файлы мотора». После этого в списках PID только то, что есть у этого мотора,
при публикации описания новых PID вкладываются в настройки, а SYNC на приборе скачивает словарь ошибок.
`mevd1724` — блок мотора N20.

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
