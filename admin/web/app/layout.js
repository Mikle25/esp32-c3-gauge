import "./globals.css";

export const metadata = { title: "Gauge BMW" };

export default function RootLayout({ children }) {
  return (
    <html lang="ru">
      <body>{children}</body>
    </html>
  );
}
