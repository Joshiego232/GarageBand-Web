# Tauri desktop preview

GarageBand Web Studio is beginning a gradual desktop-shell migration from Electron to Tauri 2. The existing Next.js/React DAW, Zustand project model, Web Audio engine, SoundFont support, Android Capacitor build, and browser application remain in place.

## Current migration scope

The first preview targets Linux x86_64 as an AppImage, suitable for testing in ChromeOS Linux (Crostini). The AppImage configuration bundles Tauri's GStreamer media framework because audio playback is a core DAW requirement; this increases the artifact size. The existing Electron installer and all other delivery workflows remain unchanged.

The production Tauri app starts the existing Next.js standalone server as a bundled Node.js sidecar on fixed loopback port 3211. The server is bound to 127.0.0.1, not a network interface. Port 3211 is separate from the current Electron app's port 3210. Keeping the port stable is important because browser IndexedDB storage is origin-scoped; changing the port at every launch would make locally saved projects appear to vanish.

During development, Tauri uses the existing Next.js development server on port 3000.

## Build locally on Debian/Ubuntu

Install Node.js 22 or newer and the Rust stable toolchain first. Then install Tauri's Linux development dependencies:

```bash
sudo apt update
sudo apt install -y \
  libwebkit2gtk-4.1-dev \
  build-essential \
  curl \
  wget \
  file \
  libxdo-dev \
  libssl-dev \
  libayatana-appindicator3-dev \
  librsvg2-dev
```

From the repository root:

```bash
npm ci
npm run tauri:dev
```

To build an AppImage:

```bash
npm run tauri:build:appimage
```

The generated package is placed under:

```text
src-tauri/target/release/bundle/appimage/
```

The Tauri build command runs the existing production build, prepares the existing Next.js standalone server, and copies the active Node.js runtime into the target-triple sidecar location. No system Node.js installation is required to run the packaged desktop application.

## Run the AppImage on Chromebook

After downloading the AppImage into Linux files:

```bash
chmod +x GarageBand-Web-Studio*.AppImage
./GarageBand-Web-Studio*.AppImage
```

AppImage's FUSE mount may not work in Crostini by default. When the runtime reports a FUSE error, try its extraction fallback:

```bash
./GarageBand-Web-Studio*.AppImage --appimage-extract-and-run
```

This fallback extracts the AppImage and launches it without mounting through FUSE. It requires additional temporary disk space.

## Data safety and migration status

The Tauri preview deliberately does not delete or modify the existing Electron application's browser profile or IndexedDB databases. Existing local projects and recordings remain in their original application storage until a separately tested .gbws export/import migration is implemented.

Before replacing Electron as the default desktop download, the preview must pass:
- Startup and clean shutdown in Crostini.
- Instrument and SoundFont playback.
- AudioWorklet loading and sample playback.
- Recording and imported-audio playback.
- MIDI input and export.
- Effects, automation, routing and master output.
- WAV, MP3 and stem rendering.
- Project save, reopen and recovery tests.

The AppImage workflow is a preview build only. It does not publish a production release or replace the Android APK, browser application, or Electron installers.
