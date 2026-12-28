# MultiSamplomatic V5

**Subject Audio · Release 5.3.0 · VST3 multisampler**

A streamlined, multi-output sampler designed around working quickly with audio samples and MIDI inside REAPER. Load individual hits, slice loops non-destructively, build layered instruments and route samples to separate mixer channels.

![MultiSamplomatic V5 in the Studio layout](docs/screenshots/studio.png)

## Features

- 128 sample slots, dynamic lanes and 16 stereo output pairs.
- Key and velocity zones, root-note tuning, sample reverse and one-shot playback.
- Poly, Mono or Legato per slot, with glide, and a STOP ALL button.
- SPEED per slot: time stretch in REAPER (in Classic mode it changes pitch like tape).
- Envelope curves, a draggable filter response graph, NORMALISE and SPREAD KEYS.
- Sample search, ROOT keys read from note names in file names, and copy/paste of slot sound settings.
- Small waveforms in the mapping zones, and sample names on REAPER's piano roll.
- REAPER scripts to load one or several samples straight from the Media Explorer.
- Waveform trimming, zoom and remembered source-file views.
- Graphical volume ADSR, plus a filter envelope with its own ADSR, amount and velocity control.
- Velocity to volume and to sample start, with Linear, Soft and Hard curves and optional inversion.
- KEEP LENGTH per slot: in REAPER, transpose without changing length using its pitch shifters (élastique, SoundTouch, Rubber Band and others).
- Sample interpolation, sustain pedal (CC64), slot selection with the arrow keys and a playback line on the waveform.
- Independent loop points, Continuous and Sustain looping, WAV loop metadata import and adjustable overlap crossfade (XFADE).
- Per-sample or global low-pass, high-pass, band-pass and notch filtering, pitch bend, gain and pan.
- Smart key-zone and velocity-layer drag-and-drop import, zone duplication using Alt+Drag, multi-selection editing and undo/redo.
- MIDI CC learn and adjustable mapping ranges; master volume (CC7) and pan (CC10).
- 516 host automation parameters, grouped by slot.
- Missing sample protection, manual and folder-based recovery, and portable kits with copied audio. See [sample management](docs/RELEASE2_SAMPLE_MANAGEMENT.md).
- Project state and reusable kits.
- Three layouts: Studio, Compact and Classic. Right-click the plug-in title to choose.
- Optional REAPER bridge for importing selected Arrange audio items, keeping trim boundaries and optionally rendering altered pitch or playback rate.
- Optional strict graphical zero-crossing snap, sample-level waveform zoom and anti-click fades.
- 16 choke groups, 16 round-robin groups with four selection modes, and per-slot mute/solo.

## Getting started

1. Build the VST3 following [Build instructions](docs/BUILD.md), or install a compatible prebuilt VST3 bundle when available from the project's releases.
2. Insert MultiSamplomatic V5 as an instrument. Load or drag audio files into the sampler, map the samples to MIDI notes, and play.
3. For separate outputs, configure your host's routing. For importing from REAPER Arrange, load the optional [bridge scripts](docs/REAPER_BRIDGE.md). For loading from the Media Explorer, see [the Media Explorer scripts](docs/REAPER_BRIDGE.md#media-explorer-scripts).

[**Download the illustrated V5.3.0 user manual (PDF)**](https://raw.githubusercontent.com/djsubject/MultiSamplomatic_V5/main/docs/MultiSamplomatic_V5.3.0_User_Manual.pdf) · [Build instructions](docs/BUILD.md) · [Release notes](CHANGELOG.md) · [Known limitations](docs/KNOWN_LIMITATIONS.md) · [Release provenance](docs/RELEASE_PROVENANCE.md)
## Supported and tested environments

| Platform | Status |
| --- | --- |
| Windows x64 with REAPER | Main tested platform; real-world beta testing of each release, including 5.2 projects sounding identical in 5.3 (user-reported). |
| macOS (Intel / Apple Silicon) | CMake build guidance provided; build and host behaviour not yet verified. |
| Linux x64 (native VST3) | Community builds of 5.1 and 5.2 contributed by axel_ef. 5.1 was built on LMDE 7 / Debian 13 without source modifications, and tested by the contributor in REAPER 7.86+dev1221 and Ardour 9.10.45. 5.3 has not yet been verified. |

The REAPER Lua bridge is written for Windows, macOS and Linux, and has been tested on Windows and Linux. macOS is untested. Ordinary file-based sampling does not need the bridge.

## Screenshots

![Filter envelope](docs/screenshots/filter-envelope.png)

![Compact layout](docs/screenshots/compact.png)

![Classic layout](docs/screenshots/classic.png)

![PITCH MODE menu with REAPER's pitch shifters](docs/screenshots/pitch-mode.png)

![Velocity layers sharing one key zone](docs/screenshots/velocity-layers.png)

![Loop markers and playback line](docs/screenshots/loop-crossfade.png)

See the [release notes](CHANGELOG.md) for what changed in 5.3.

## Community development

This project is shared with the community for further development. Fixes, forks, portability work and improvements are welcome. Please report bugs on the [REAPER forum thread](https://forum.cockos.com/showthread.php?t=313523), with your OS, host version, reproduction steps and relevant settings. See [CONTRIBUTING.md](CONTRIBUTING.md).

The original sampler and bridge source is licensed under [0BSD](LICENSE), with no requirement to personally credit the creator. JUCE and its bundled components have separate licences; a distributed JUCE-linked VST3 must comply with those terms. See [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).

No sample library is included. Projects and reference-only kits use external audio paths. Portable kits copy audio into a companion folder.

## Thanks

- **Maciej Czub** (maciejczub): the REAPER pitch shifting behind KEEP LENGTH; in 5.3 the performance work (lower CPU and memory use), the filter graph, the draggable envelope comforts and the idea for waveforms in the mapping zones.
- **axel_ef**: the community Linux builds of 5.1 and 5.2.
