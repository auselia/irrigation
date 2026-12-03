import type { NextConfig } from "next";

const isDev = process.env.NODE_ENV !== "production";
const supabaseUrl = process.env.NEXT_PUBLIC_SUPABASE_URL;
const supabaseHosts = supabaseUrl ? [supabaseUrl, supabaseUrl.replace(/^http/, "ws")] : [];

// Inline scripts are needed for hydration (a nonce would force every page dynamic, and they all
// are anyway, but this keeps it simple). Everything else is locked down: no framing, no foreign
// form targets, network access only to ourselves and Supabase.
const csp = [
  "default-src 'self'",
  // accounts.google.com/gsi: Google's own sign-in button (script, its iframe, styles, FedCM calls).
  `script-src 'self' 'unsafe-inline'${isDev ? " 'unsafe-eval'" : ""} https://accounts.google.com/gsi/client`,
  "style-src 'self' 'unsafe-inline' https://accounts.google.com/gsi/style",
  "frame-src https://accounts.google.com/gsi/",
  "img-src 'self' data: blob: https://lh3.googleusercontent.com",
  "font-src 'self' data:",
  `connect-src 'self' ${supabaseHosts.join(" ")} https://accounts.google.com/gsi/`,
  "frame-ancestors 'none'",
  "base-uri 'self'",
  // The Google sign-in starts as a form post to our own action, which redirects to Supabase.
  `form-action 'self' ${supabaseUrl ?? ""} https://accounts.google.com`.trim(),
  "object-src 'none'",
].join("; ");

const securityHeaders = [
  { key: "Content-Security-Policy", value: csp },
  { key: "X-Frame-Options", value: "DENY" },
  { key: "X-Content-Type-Options", value: "nosniff" },
  { key: "Referrer-Policy", value: "strict-origin-when-cross-origin" },
  { key: "Permissions-Policy", value: "camera=(), microphone=(), geolocation=(), payment=()" },
  { key: "Strict-Transport-Security", value: "max-age=31536000" },
  // An internal tool: never in search results.
  { key: "X-Robots-Tag", value: "noindex, nofollow" },
];

const nextConfig: NextConfig = {
  poweredByHeader: false,
  // Recordings-only for now: the irrigation overview is hidden until the rig runs (see (app)/layout.tsx).
  async redirects() {
    return [{ source: "/", destination: "/recordings", permanent: false }];
  },
  async headers() {
    return [{ source: "/:path*", headers: securityHeaders }];
  },
  turbopack: {
    rules: {
      "*.css": {
        loaders: ["@tailwindcss/turbopack"],
        as: "*.css",
      },
    },
  },
};

export default nextConfig;
