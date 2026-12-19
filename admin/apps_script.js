// Скрипт для Google Sheets: принимает журнал от админки и кладёт его отдельным листом.
// Вставить в таблицу: Расширения → Apps Script. Свойство скрипта TOKEN — тот же пароль, что SHEETS_TOKEN на Vercel.
function doPost(e) {
  const input = JSON.parse(e.postData.contents);
  if (input.token !== PropertiesService.getScriptProperties().getProperty("TOKEN")) return reply({ ok: false, error: "token" });
  const spreadsheet = SpreadsheetApp.getActive();
  let name = input.name;
  for (let n = 2; spreadsheet.getSheetByName(name); n++) name = input.name + " (" + n + ")";
  const sheet = spreadsheet.insertSheet(name);
  const rows = [input.header].concat(input.rows);
  sheet.getRange(1, 1, rows.length, input.header.length).setValues(rows);
  return reply({ ok: true, sheet: name });
}

function reply(body) {
  return ContentService.createTextOutput(JSON.stringify(body)).setMimeType(ContentService.MimeType.JSON);
}
