// На Vercel /api ведёт в Python (см. ../vercel.json). Локально — на uvicorn :8000.
export default {
  async rewrites() {
    return process.env.NODE_ENV === "development"
      ? [{ source: "/api/:path*", destination: "http://127.0.0.1:8000/api/:path*" }]
      : [];
  },
};
