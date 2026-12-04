#!/usr/bin/env node
import { chmod, copyFile, cp, mkdir, readdir, rm, stat } from "node:fs/promises";
import path from "node:path";
import { execFileSync } from "node:child_process";

const root = process.cwd();
const standaloneSource = path.join(root, "desktop", "standalone");
const tauriDir = path.join(root, "src-tauri");
const binariesDir = path.join(tauriDir, "binaries");
const resourcesDir = path.join(tauriDir, "resources");
const standaloneTarget = path.join(resourcesDir, "standalone");
const launcherTarget = path.join(resourcesDir, "launch-server.cjs");

async function exists(file) {
  try {
    await stat(file);
    return true;
  } catch {
    return false;
  }
}

if (!(await exists(path.join(standaloneSource, "server.js")))) {
  throw new Error(
    "The Next.js standalone server is missing. Run 'npm run build' before preparing Tauri.",
  );
}

if (process.platform !== "linux") {
  throw new Error(
    "The initial Tauri sidecar preparation targets Linux only. Windows and macOS packaging will be added after the Chromebook AppImage preview is verified.",
  );
}

const rustInfo = execFileSync("rustc", ["-vV"], { encoding: "utf8" });
const hostLine = rustInfo.split(/\r?\n/).find((line) => line.startsWith("host:"));
const targetTriple = hostLine?.slice("host:".length).trim();
if (!targetTriple) {
  throw new Error("Could not determine the Rust host target triple. Install the Rust toolchain first.");
}

const sidecarTarget = path.join(binariesDir, "node-" + targetTriple);

await mkdir(binariesDir, { recursive: true });
for (const entry of await readdir(binariesDir)) {
  if (entry.startsWith("node-")) {
    await rm(path.join(binariesDir, entry), { force: true });
  }
}

await copyFile(process.execPath, sidecarTarget);
await chmod(sidecarTarget, 0o755);
const nodeVersion = execFileSync(sidecarTarget, ["--version"], { encoding: "utf8" }).trim();

await mkdir(resourcesDir, { recursive: true });
await rm(standaloneTarget, { recursive: true, force: true });
await cp(standaloneSource, standaloneTarget, { recursive: true, force: true });

if (!(await exists(launcherTarget))) {
  throw new Error("The Tauri Node sidecar launcher is missing from src-tauri/resources.");
}

console.log("Prepared Tauri resources:");
console.log("  Rust target: " + targetTriple);
console.log("  Node sidecar: " + path.relative(root, sidecarTarget) + " (" + nodeVersion + ")");
console.log("  Next.js bundle: " + path.relative(root, standaloneTarget));
