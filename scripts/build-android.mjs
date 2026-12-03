#!/usr/bin/env node
import { copyFile, mkdir, mkdtemp, rename, rm, stat } from "node:fs/promises";
import os from "node:os";
import path from "node:path";
import { spawnSync } from "node:child_process";
import { fileURLToPath } from "node:url";

const root = path.resolve(path.dirname(fileURLToPath(import.meta.url)), "..");
const apiDir = path.join(root, "src", "app", "api");
const publicDir = path.join(root, "public");
const publicWorklet = path.join(publicDir, "spessasynth_processor.min.js");
const sourceWorklet = path.join(
  root,
  "node_modules",
  "spessasynth_lib",
  "dist",
  "spessasynth_processor.min.js",
);
const nextBin = path.join(root, "node_modules", "next", "dist", "bin", "next");
const tempDir = await mkdtemp(path.join(os.tmpdir(), "garageband-android-build-"));
const apiBackup = path.join(tempDir, "api");
const workletBackup = path.join(tempDir, "spessasynth_processor.min.js.backup");

async function exists(file) {
  try {
    await stat(file);
    return true;
  } catch {
    return false;
  }
}

let apiMoved = false;
let workletExisted = false;

try {
  if (!(await exists(sourceWorklet))) {
    throw new Error("The SpessaSynth AudioWorklet processor is missing from node_modules.");
  }

  await mkdir(publicDir, { recursive: true });
  if (await exists(apiDir)) {
    await rename(apiDir, apiBackup);
    apiMoved = true;
  }

  workletExisted = await exists(publicWorklet);
  if (workletExisted) await copyFile(publicWorklet, workletBackup);
  await copyFile(sourceWorklet, publicWorklet);
  await rm(path.join(root, "out"), { recursive: true, force: true });

  console.log("Building the Chromebook static web bundle...");
  const result = spawnSync(process.execPath, [nextBin, "build"], {
    cwd: root,
    stdio: "inherit",
    env: {
      ...process.env,
      BUILD_TARGET: "android",
      NEXT_PUBLIC_ANDROID_BUILD: "1",
      NEXT_TELEMETRY_DISABLED: "1",
    },
  });

  if (result.error) throw result.error;
  if (result.status !== 0) {
    throw new Error("Next.js Android static export failed with exit code " + result.status);
  }
  if (!(await exists(path.join(root, "out", "index.html")))) {
    throw new Error("Static export completed without out/index.html.");
  }

  console.log("Android web assets prepared in out/.");
} finally {
  if (apiMoved) {
    await rm(apiDir, { recursive: true, force: true });
    await rename(apiBackup, apiDir);
  }
  if (workletExisted) {
    await copyFile(workletBackup, publicWorklet);
  } else {
    await rm(publicWorklet, { force: true });
  }
  await rm(tempDir, { recursive: true, force: true });
}
