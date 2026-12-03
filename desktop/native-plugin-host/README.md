# Native Plugin Host (JUCE)

This is an optional C++20 standalone desktop host. It is separate from the
Next.js/Web Audio engine: browsers cannot load native VST, VST3, or AU binaries.
The host scans installed formats and provides a plugin manager with Add
destinations for a MIDI instrument, MIDI FX, instrument inserts, live audio
input inserts, and master inserts. It routes the on-screen keyboard and enabled
MIDI inputs to the instrument, processes live audio inputs, and opens plugin
editors with generic parameter controls when a plugin has no editor.

Choose an insert destination in the top bar, find a plugin in the manager, and
click Add. Use the slot power button to bypass it or click its name to open the
plugin editor. Audio and MIDI device selection is available from Audio / MIDI
Settings.

## Status and compatibility boundaries

- VST3 support depends on a JUCE build with `JUCE_PLUGINHOST_VST3=1`.
- AU is compiled only on macOS and requires `JUCE_PLUGINHOST_AU=1`.
- VST2 is disabled by default. It requires a separately licensed legacy
  Steinberg VST2 SDK and a JUCE build configured with VST hosting enabled.
  No VST2 SDK or proprietary plugin binaries are included here.
- This module does not claim certification or universal compatibility with
  Kontakt, Waves, Serum, or other commercial plugins. Test each plugin, format,
  OS, architecture, and version in a properly licensed environment.
- Plugin changes are hosted in this standalone app only. It is not connected
  to the web/Electron DAW's tracks or project format, and the current host does
  not save or restore complete sessions.
- The runtime processes stereo main outputs and currently does not route
  instrument auxiliary outputs into separate mixer channels. The signal-chain
  class exposes bus discovery and latency compensation helpers, but full DAW
  mixer-wide PDC and multi-output routing are not integrated in this app.
- The host prepares plugins for blocks up to 8192 samples. A larger device
  callback is muted and reported in the status bar rather than passed to an
  unprepared processor.
- Third-party processors currently execute in-process. A production out-of-
  process host needs a separately built helper, authenticated local IPC,
  bounded audio/MIDI transport, crash supervision, and plugin-specific QA. The
  process boundary is documented below but is not falsely represented as
  implemented by this module.
- Project persistence should store a `PortablePluginId` and plugin state
  separately. AU-to-VST3 matching is a best-effort name/manufacturer fallback,
  not a guarantee of equivalent state or sound.

## Build

Install CMake 3.22+ and a C++20 compiler. CMake fetches the pinned JUCE 8.0.6
source on the first configure. Alternatively, point `JUCE_SOURCE_DIR` at an
existing JUCE checkout:

```sh
cmake -S desktop/native-plugin-host -B build/native-host
cmake --build build/native-host --config Release
```

The repo's existing web desktop target remains unchanged. VST2 is intentionally
opt-in and is not enabled by the default build. Verify that your use of JUCE
complies with its applicable license.

## Host and IPC architecture

```mermaid
flowchart LR
  UI["JUCE UI thread<br/>plugin manager / channel slots / editor wrapper"]
  SCAN["Plugin scan worker<br/>formats / catalog / validation status"]
  AUDIO["DAW audio thread<br/>preallocated buffers / transport / MIDI"]
  CHAIN["TrackSignalChain<br/>MIDI FX -> instrument -> audio FX"]
  PDC["Mixer graph<br/>latency reporting and path compensation"]
  HELPER["Optional isolated helper process<br/>(future integration boundary)"]
  SHM["Bounded shared-memory audio/MIDI rings"]
  IPC["Local control socket / named pipe"]
  EDITOR["Native editor view<br/>JUCE peer; OS child-view embedding is platform-specific"]

  UI -->|"commands / immutable snapshots"| SCAN
  SCAN -->|"catalog snapshots"| UI
  UI -->|"stop callback, update chain, prepare on restart"| CHAIN
  AUDIO --> CHAIN --> PDC
  CHAIN -. "not implemented in this module" .-> SHM
  SHM -. "not implemented in this module" .-> HELPER
  UI -. "not implemented in this module" .-> IPC
  IPC -. "not implemented in this module" .-> HELPER
  UI --> EDITOR
```

Audio-thread constraints apply to host-owned code: allocate and prepare
processors before playback, avoid locks and file access in `processBlock`, and
pause the device callback while changing the chain before re-preparing it.
Host-owned MIDI ingress uses a bounded lock-free queue; audio buffers and MIDI
storage are prepared before callbacks begin. A callback larger than the
prepared maximum is muted and reported. A plugin itself is third-party code
and may allocate or block despite the host's constraints.

JUCE presents native plugin editors as JUCE components. Embedding arbitrary
foreign `NSView`, `HWND`, or X11/Wayland windows in another process is
platform-specific and deliberately not faked by this wrapper.
