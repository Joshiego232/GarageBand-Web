import type { NextConfig } from "next";

const isAndroidBuild = process.env.BUILD_TARGET === "android";

const nextConfig: NextConfig = isAndroidBuild
  ? {
      output: "export",
      trailingSlash: true,
      images: { unoptimized: true },
      reactStrictMode: false,
    }
  : {
      output: "standalone",
      reactStrictMode: false,
    };

export default nextConfig;
