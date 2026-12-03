# GarageBand Web Studio

An original browser-based digital audio workstation for Windows, macOS and ChromeOS. It combines the full-stack Next.js studio with selected creative workflows from the Soundstage DAW project in one application.

> This project is not affiliated with Apple. It does not include Apple's proprietary GarageBand/Logic assets or sound packs.

## What is in the merged app

- **Multitrack DAW workspace:** timeline, MIDI and audio regions, transport, loop/cycle, piano roll, mixer, EQ, sends, recording, library, and song management.
- **Soundstage workflow additions:** 16-step drum sequencer for MIDI drum tracks, plus import and export of Soundstage `.soundstage.json` project files.
- **Shared MIDI model:** step-sequencer hits are stored as MIDI notes, so they remain editable in the piano roll and work with playback and WAV rendering.
- **Sampled instruments:** 120 SoundFont and sample-backed patches, including 20 stage-keyboard-inspired presets and layered piano/pad/string combinations, plus 10 original additive synth presets. The stage sounds use the credited MusyngKite General MIDI bank; they are not Nord or Yamaha factory recordings.
- **Project storage:** projects and their audio media can be saved locally or synced to a user account across devices.
- **Audio output:** Web Audio playback, microphone recording where the browser permits it, WAV bounce, MIDI export, and audio-file import.

## Technology

- Next.js App Router, React, TypeScript
- Web Audio API and `smplr` sample playback
- Zustand project state
- IndexedDB for local project and audio storage
- Tailwind CSS and shadcn-style UI components

## Run locally

1. Install Node.js 22 or newer.
2. Install dependencies:

   ```bash
   npm install
   ```

3. Start the development server:

   ```bash
   npm run dev
   ```

4. Open `http://localhost:3000`.

Production build:

```bash
npm run lint
npm run typecheck
npm run build
npm start
```

Microphone recording requires HTTPS (or localhost), browser permission and a supported input device. Sampled patches need network access on first load; the sampler caches decoded samples for the current browser audio session. If a sample source cannot be reached, the app falls back to its built-in synthesis patches.

## Soundstage project interchange

Use **File → Import Soundstage Project JSON…** or **File → Export Soundstage Project JSON…**. MIDI tracks, regions, notes, tempo, meter, project key, loop settings, mixer settings and supported drum patterns are translated to the native DAW model.

Soundstage JSON files do not contain their IndexedDB audio blobs. Audio clips therefore cannot be transferred through the JSON bridge; import the original audio files again after moving a session. Native audio assets stay in the browser's local storage and are not uploaded to GitHub.

## Accounts and cloud project storage

The app keeps browser-local saves and adds optional Supabase accounts. Use the account button in the top menu or **File → My Songs** to create an account, sign in, reset a password, or open saved projects. **File → Save** and **My Songs → Save Current Song** save locally and, when signed in, sync the project to the account. Existing local songs can be synced by opening one, signing in, and saving it again.

Cloud saves include imported/recorded audio, custom sampler audio, and any imported SoundFont used by the project. Audio and project data are private to the signed-in user through Supabase Row Level Security and a private Storage bucket. Built-in and remote sample libraries continue to load from their existing sources. Cloud audio uploads require adequate Supabase Storage limits and may take time for large projects.

To enable cloud accounts:

1. Create a Supabase project and enable email/password authentication. Configure the project's Site URL and allowed redirect URLs for both local development and your deployed app. Set up email delivery for confirmations and password resets.
2. In the Supabase SQL Editor, run [`supabase/schema.sql`](./supabase/schema.sql). It creates the project table, private audio bucket, and owner-only access policies.
3. Set these public client environment variables in `.env.local` for development and in your deployment environment:

   ```dotenv
   NEXT_PUBLIC_SUPABASE_URL=https://your-project.supabase.co
   NEXT_PUBLIC_SUPABASE_ANON_KEY=your-public-anon-key
   ```

   The anon key is intended for browser use and is restricted by the SQL Row Level Security policies. Never expose a Supabase `service_role` key in a `NEXT_PUBLIC_` variable or in client code.

Without those environment variables, browser-local project saving continues to work; cloud account controls remain unavailable. Local projects are not automatically uploaded: open and save each project while signed in to sync it.

The app stores user recordings and imported audio in the user's private Supabase project storage. GitHub stores application source and documentation only; it should never receive private recordings or project audio.

## Sample credits and licenses

- **Piano:** Splendid Grand Piano, using AKAI piano samples released to the public domain by the Splendid Grand Piano sample project. See [sfzinstruments/SplendidGrandPiano](https://github.com/sfzinstruments/SplendidGrandPiano).
- **Orchestral strings:** FluidR3 GM soundfont, credited to Frank Wen and contributors and distributed under [Creative Commons Attribution 3.0](https://creativecommons.org/licenses/by/3.0/). The sample-loading code requests the `string_ensemble_1` General MIDI program from the FluidR3 GM set.
- **Sampler engine:** [`smplr`](https://github.com/danigb/smplr), used as a Web Audio sample playback library. See its repository for its own license and notices.

The instrument library supports text search, categories, favorites and recently auditioned patches. See [`docs/SAMPLE_ATTRIBUTION.md`](docs/SAMPLE_ATTRIBUTION.md) for the asset-level notes.

## Repository layout

- `src/app` — Next.js application and remaining API routes
- `src/components/daw` — timeline, editor, sequencer, mixer and studio UI
- `src/lib/daw` — project model, state, audio engine, sample-backed instruments, MIDI and Soundstage bridge
- `docs` — architecture, data interchange and audio attribution

## Feature status

The source contains the core DAW workflows listed above. Browser/device support varies for microphone access, MIDI devices and audio codecs. Cloud authentication and multi-user cloud sync are not implemented. For the exact current state of any feature, prefer the implementation and tests over roadmap language.

## Chromebook Linux desktop package

The Linux desktop installer is produced for both Chromebook Linux architectures:

- `GarageBand-Linux-x64` — use on an `amd64` / `x86_64` Chromebook.
- `GarageBand-Linux-arm64` — use on an `arm64` Chromebook.

Check your Linux architecture with:

```bash
dpkg --print-architecture
```

Download the matching artifact from the latest successful **Desktop Installers** run in GitHub Actions, extract the ZIP, then install the `.deb` from the Linux terminal. For example:

```bash
sudo apt install ./GarageBand-Web-Studio-1.4.0-amd64.deb
```

Use the filename ending in `arm64.deb` instead when your architecture is `arm64`. Launch **GarageBand Web Studio** from the ChromeOS app launcher. The package runs the Next.js server locally inside Electron and does not need a Codespace to remain running.

## Chromebook Android APK

The Android package is a universal Capacitor/WebView APK built from the same DAW UI. It is signed with a stable development/debug key for repeatable personal sideload updates; it is not a Play Store release. The Android build uses the DAW's local composer fallback because the hosted AI composer API requires a server. Sample libraries and optional cloud features may still need an internet connection.

To install it on a compatible Chromebook:

1. Enable Linux in **Settings → About ChromeOS → Developers → Linux development environment** if it is not already enabled.
2. Open **Settings → Linux → Develop Android apps** and enable **ADB debugging**. Allow the Chromebook to restart and approve the Android debugging prompt after reboot. Managed Chromebooks may block this setting.
3. Download the `GarageBand-Chromebook-APK` artifact from the latest successful **Chromebook Android APK** workflow run. Extract the ZIP and put `GarageBand-Web-Studio-Chromebook-1.4.0.apk` in the **Linux files** area of the ChromeOS Files app.
4. In the Linux Terminal, install ADB and connect to ChromeOS:

   ```bash
   sudo apt update
   sudo apt install -y adb
   adb connect arc
   ```

5. Approve the debugging authorization prompt on the Chromebook, then install the APK:

   ```bash
   adb install -r ~/GarageBand-Web-Studio-Chromebook-1.4.0.apk
   ```

6. Open **GarageBand Web Studio** from the ChromeOS app launcher.

For later updates signed with the same development key, use the same `adb install -r` command. To remove the app instead, run `adb uninstall com.joshiego.garagebandwebstudio`.

This supported ADB-on-ChromeOS method does not require putting the Chromebook into Developer Mode. Google documents the on-device steps and terminal commands in its [ChromeOS Android deployment guide](https://developer.android.com/develop/devices/chromeos/learn/development-environment).

## macOS desktop installer

The macOS desktop edition is built from the same latest DAW source using Electron. GitHub Actions produces separate packages for Intel Macs (x64) and Apple silicon Macs (arm64).

To download the latest build:

1. Open the repository's **Actions** tab.
2. Select **Desktop Installers** and open the newest successful run on the `fix/ci-build` branch.
3. Download `GarageBand-macOS-arm64` for Apple silicon or `GarageBand-macOS-x64` for Intel.
4. Open the `.dmg` and drag **GarageBand Web Studio** into **Applications**. The accompanying `.zip` contains the same app bundle.

These builds are not signed or notarized with an Apple Developer ID. macOS may show a Gatekeeper warning the first time the app is opened. Only open the app if you trust the repository and the downloaded artifact; Control-click the app in Applications and choose **Open** to approve an unsigned build.

## Windows desktop installer

The Windows desktop edition is packaged from this same web/DAW source, so the desktop app includes the current instrument library, plugin artwork, pedalboard and performance updates.

To download the latest build:

1. Open the repository's **Actions** tab.
2. Select **Desktop Installers**.
3. Open the newest successful run on the `fix/ci-build` branch.
4. Download the `GarageBand-Windows-x64` artifact and extract the ZIP.
5. Run `GarageBand-Web-Studio-Setup-1.4.0-x64.exe`.

The installer runs the Next.js studio locally inside Electron. It does not require a separately installed Node.js runtime, a Codespace or an always-on hosted website. Project data and audio storage remain local to the desktop app's browser profile.

The installer is not code-signed by default, so Windows SmartScreen may show an unsigned-app warning.

An optional standalone JUCE VST3/AU plugin host lives in [`desktop/native-plugin-host`](./desktop/native-plugin-host). It has a plugin manager and insert slots for instrument, MIDI FX, audio-input, instrument, and master processing. It is not connected to the browser/Electron DAW's tracks or projects; native plugins cannot be loaded by a web page. See its README for current platform support and limitations.
