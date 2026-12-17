# Release notes

## V5 — Release 2 (5.0.1)

- Preserve missing sample references and settings; protect occupied missing slots against accidental replacement.
- Manual Locate and folder-based recovery, including ambiguous-match selection and grouped undo.
- Portable kit export copies source files once per unique path, uses separate numbered folders for filename collisions, and avoids overwriting previous exports.
- Existing reference-only kits remain supported. Product identity and automation parameters are unchanged.
- Release 2 Alpha 3 engine retained without functional changes. Final smoke test pending.

## V5 — Release 1 (5.0.0)

First public source release, based on the tested V5 Beta 2A feature set. The original user reported all 30 Beta 2A tests passing after extensive staged testing of the earlier builds.

- Source, DSP, GUI, state format, 516 parameter identities/order and bridge Lua scripts preserved without modification.
- Public vendor: Subject Audio. Product: MultiSamplomatic V5. The existing 5.0.0 version and plug-in codes are unchanged.
- Loop playback sustains while the note is held; XFADE (0–100 source milliseconds) blends the tail and head of the trimmed sample region. Zero retains the existing hard wrap. Crossfade is limited by the trim length. It shortens the repeat period, which may change perceived pitch on very short tonal loops.
- Volume velocity depth and inversion, Alt+Drag zone copying, and remembered waveform views per source file.
- Compact and Classic layouts, resizing and screen fitting.
- Complete V4 mapping, automation, undo, multi-output and Windows REAPER integration feature set retained.
- New public README, illustrated manual, Windows/macOS/Linux build instructions, corrected Windows build workflow and 0BSD licence for original project code.

**Not included:** independent loop markers/embedded loop metadata, per-sample filter ADSR, or real-time independent time-stretch. These are outside the frozen Release 1 scope.

**Platform validation:** original user tested Windows/REAPER. The updated package itself has not yet been compiled or host-tested. macOS and Linux need community validation.
