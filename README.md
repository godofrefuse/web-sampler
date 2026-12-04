# Web Sampler

*by [Nøkk](https://nokk.cc)*

Sample anything you can hear. Shape it into anything you want.

Web Sampler is a sampler built around the web. Browse any site inside the app and take the sound
that's playing, or paste a link to download its audio (or the video, keeping its sound). Every take
lands in a clip list with its tempo, key and quality already read.

Trim, fade, loop, transpose and fine-tune clips on the wave. Play them on the Sampler and the Drum
rack, or sequence them in the Seq and the Piano roll. Shape the sound with EQ, Dynamics, FX, Color,
Glitch, Filter and Vocoder. Then mix on a mixer whose channels have their own effects, finish in the
Master chain with LUFS metering and a scope, and export in WAV, MP3, FLAC, Ogg and more.

**Download:** [nokk.cc/software/web-sampler](https://nokk.cc/software/web-sampler) (Windows; Mac
and Linux builds are coming).

## Features

- **Sample the web:** sample from any web page, or download audio and video from a link.
- **Tempo and key:** automatic BPM, key and quality reading.
- **Wave editing:** trim, fades, loop, mono, transpose and fine tune, envelope.
- **Instruments:** Sampler, Drum rack with step sequencer, Piano roll, Looper, Arp.
- **Effects:** EQ, Dynamics, FX, Color, Glitch, XY Filter, Vocoder, Tuner and Auto-Tune, Spectrum.
- **Mix and master:** a mixer with effects on each channel, and a Master chain with LUFS and scope.
- **MIDI:** MIDI mapping and audio-to-MIDI note grabbing.
- **Modular layout:** rearrange the workspace your way.
- **AI control:** optional AI control (MCP) on your own computer, off until you turn it on.

## Building

Requirements: CMake 3.22+, Git, and a C++17 compiler (Visual Studio 2022 Build Tools on Windows,
Xcode on macOS, GCC or Clang on Linux). JUCE is downloaded automatically.

On Windows, the in-app browser uses WebView2. Put its NuGet package in `.deps/nuget` first:

```bash
nuget install Microsoft.Web.WebView2 -OutputDirectory .deps/nuget
```

Then:

```bash
cmake -B build
cmake --build build --config Release --target Bug
```

The app is at `build/Bug_artefacts/Release/Web Sampler.exe` (Windows) or `Web Sampler.app` (macOS;
the build downloads Chromium for page capture). `Bug` is the project's internal target name.

A fresh JUCE download doesn't include the WebView2 background fix in
`patches/juce-webview-background.patch`. If resizing the page flashes white, apply it to
`build/_deps/juce-src`.

### Tests

The analysis tests (the Note Grabber's notes and chords, the Sampler's root note) need no audio
device or window:

```bash
cmake -S tests -B build-tests
cmake --build build-tests --config Release
ctest --test-dir build-tests -C Release --output-on-failure
```

### Release packages

`packaging/windows/make-release.ps1 -Build` builds the optimised release and writes
`dist/Web-Sampler-<version>-windows.zip` (a `Web Sampler` folder with the exe and its Clips,
Downloads, Logs and Saves folders) and the exe alone, which the in-app updater downloads.
`packaging/linux/make-release.sh` and `.github/workflows/macos.yml` do the same for Linux and Mac.
The version is set once, in `CMakeLists.txt`.

## Licence

Web Sampler is free software under the [GNU AGPLv3](LICENSE). It is built on
[JUCE](https://juce.com) (AGPLv3) and includes Steinberg's ASIO SDK (GPLv3) on Windows.

It also includes:

- [Plaits](https://github.com/pichenettes/eurorack) and stmlib by Emilie Gillet (MIT), in
  `Source/third_party/plaits` and `Source/third_party/stmlib`
- [ymfm](https://github.com/aaronsgiles/ymfm) by Aaron Giles (BSD 3-Clause), in `Source/third_party/ymfm`
- dywapitchtrack by Antoine Schmitt (MIT), in `Source/third_party/dywapitchtrack`
- Icons from [Lucide](https://lucide.dev) (ISC, see `Assets/LICENSE-lucide.txt`)
