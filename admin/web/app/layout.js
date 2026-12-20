import { AppRouterCacheProvider } from "@mui/material-nextjs/v16-appRouter";
import Providers from "./Providers";

export const metadata = { title: "Gauge BMW" };
export const viewport = { width: "device-width", initialScale: 1 };

export default function RootLayout({ children }) {
  return (
    <html lang="ru">
      <body>
        <AppRouterCacheProvider>
          <Providers>{children}</Providers>
        </AppRouterCacheProvider>
      </body>
    </html>
  );
}
