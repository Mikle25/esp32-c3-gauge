import { useState } from "react";
import Alert from "@mui/material/Alert";
import Button from "@mui/material/Button";
import Card from "@mui/material/Card";
import CardContent from "@mui/material/CardContent";
import List from "@mui/material/List";
import ListItem from "@mui/material/ListItem";
import ListItemText from "@mui/material/ListItemText";
import Stack from "@mui/material/Stack";
import TextField from "@mui/material/TextField";
import Typography from "@mui/material/Typography";
import { api } from "./api";

// Поиск по кодам ошибок и загрузка файлов мотора (tools/import_engine_data.py)
export default function Engine({ onUploaded }) {
  const [query, setQuery] = useState("");
  const [found, setFound] = useState(null);
  const [files, setFiles] = useState({});
  const [result, setResult] = useState(null); // { severity, text }

  async function search(event) {
    event.preventDefault();
    try {
      setFound(await api(`/api/dtc?q=${encodeURIComponent(query.trim())}`));
      setResult(null);
    } catch (error) {
      setResult({ severity: "error", text: error.message });
    }
  }

  async function upload() {
    try {
      const catalog = JSON.parse(await files.catalog.text());
      const answer = await api("/api/engine", { catalog, dtc: await files.dtc.text() });
      await onUploaded();
      setResult({ severity: "success", text: `загружено: ${answer.parameters} параметров, ${answer.faults} кодов ошибок` });
    } catch (error) {
      setResult({ severity: "error", text: error.message });
    }
  }

  const picker = (name, title, accept) => (
    <Button variant="outlined" component="label" sx={{ justifyContent: "flex-start" }}>
      {files[name] ? files[name].name : title}
      <input hidden type="file" accept={accept} onChange={(e) => setFiles({ ...files, [name]: e.target.files[0] })} />
    </Button>
  );

  return (
    <Stack spacing={2}>
      <Card variant="outlined">
        <CardContent>
          <Stack spacing={2}>
            <Typography variant="h6">Коды ошибок</Typography>
            <Stack component="form" direction="row" spacing={1} onSubmit={search}>
              <TextField label="Код или слово" value={query} required slotProps={{ htmlInput: { minLength: 2, maxLength: 60 } }}
                onChange={(e) => setQuery(e.target.value)} />
              <Button type="submit" variant="contained">Найти</Button>
            </Stack>
            {found && found.length === 0 && <Typography color="text.secondary">ничего не найдено</Typography>}
            {found && (
              <List dense disablePadding>
                {found.map((item) => (
                  <ListItem key={item.code} disableGutters divider>
                    <ListItemText primary={item.code} secondary={item.text} />
                  </ListItem>
                ))}
              </List>
            )}
          </Stack>
        </CardContent>
      </Card>

      <Card variant="outlined">
        <CardContent>
          <Stack spacing={2} sx={{ maxWidth: 480 }}>
            <Typography variant="h6">Файлы мотора</Typography>
            <Typography color="text.secondary">
              Каталог параметров и словарь ошибок делает скрипт tools/import_engine_data.py. Прибор получит словарь при SYNC.
            </Typography>
            {picker("catalog", "Выбрать catalog.json", ".json")}
            {picker("dtc", "Выбрать dtc.txt", ".txt")}
            <div>
              <Button variant="contained" disabled={!files.catalog || !files.dtc} onClick={upload}>Загрузить</Button>
            </div>
          </Stack>
        </CardContent>
      </Card>
      {result && <Alert severity={result.severity} sx={{ whiteSpace: "pre-line" }}>{result.text}</Alert>}
    </Stack>
  );
}
