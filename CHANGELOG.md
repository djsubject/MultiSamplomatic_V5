# Release notes

## V5.3.0

- Right-click a slot number or name to copy and paste its sound settings.
- Search box: type part of a sample name to jump to it (Enter for the next match).
- A note name in a file name (for example `Piano C3.wav`) sets the ROOT key when it is loaded into an empty slot.
- Files dropped on the empty space under the slot list load into new slots instead of replacing the selected one.
- Envelope: drag the sustain line to set its level; the mouse pointer shows what can be dragged (from Maciej Czub's fork).
- Envelope curves: drag the attack, decay or release line to bend it; double-click it to straighten.
- Studio is now the default layout (a layout you picked yourself is kept).
- Normalise (Studio): play selected samples at full level without changing the files.
- Spread keys (Studio): stretch the selected samples' key zones to meet each other.
- Mapping zones show a small waveform of the sample when there is room (idea from Maciej Czub's fork).
- A highlight shows that files can be dropped on the sample, envelope and filter views.
- Loading or dropping a file into a used slot now keeps its sound settings (trim, loop points and stretch reset).

- Sample names are offered to the host as piano roll note names.

- Time stretch: a per-slot SPEED control, and "Keep settings" on import from REAPER (play rate, pitch and preserve pitch). Replace the Start REAPER Bridge Listener script.

- Per-slot play mode: Poly, Mono or Legato, with glide time (replaces the SLOT POLY caption; the voice limit shows in Poly). Optional "Glide every note" also slides after the last key was lifted.

- STOP ALL button (all layouts): stops every sounding note, including one-shots and loops.

- Studio layout, Filter tab: a filter response graph you can drag (left/right cutoff, up/down resonance). Based on the filter graph in Maciej Czub's (maciejczub) interface.

Performance work by Maciej Czub (maciejczub), adapted to 5.2:

- Optional Low CPU note start (PITCH MODE menu, off by default): KEEP LENGTH notes start resampled and fade to the REAPER pitch shifter, spreading its start-up work over several blocks.
- 16 pitch shifters are kept ready.
- Slots using the same file share one copy of its audio.
- The window redraws only what has changed.
- Two extra REAPER scripts: load the last previewed Media Explorer file into a new instance, or into the current one. Several selected files load into consecutive slots when js_ReaScriptAPI (ReaPack) is installed. A third loads only the highlighted part. Load them into the Media Explorer section of the Action List.

## V5.2.0

- New Studio layout (right-click the plug-in title). Compact and Classic remain.
- Filter envelope with its own ADSR, envelope amount and velocity control.
- Velocity to sample start, and a Linear / Soft / Hard velocity curve.
- KEEP LENGTH per slot with a selectable REAPER PITCH MODE (elastique, SoundTouch, Rubber Band and others), so transposed notes keep their length. Contributed by Maciej Czub.
- Sample interpolation and safer handling of changes made while audio is playing.
- Sustain pedal (CC64), Up / Down slot selection, playback line, Shift+wheel waveform panning.
- Studio values shown with units; double-click resets them.
- New lanes default to a 2 semitone pitch bend range. Existing projects keep their saved range.
- REAPER bridge scripts renamed to V5, written for Windows, macOS and Linux (tested on Windows and Linux). The "queued" message is switched off.

Known limitation: pitch shifting can spike the CPU on live, armed tracks at very small buffers. Use 128 samples or higher, or a lighter pitch mode.

## V5.1.0

- Anti-click voice termination, endpoint fades and minimum release smoothing.
- Optional strict zero-crossing snap for graphical trim edits.
- Independent loop markers, Continuous and Sustain modes, supported embedded WAV loops on fresh import.
- Improved sample-level waveform rendering and source-length-dependent zoom.
- 16 choke groups and 16 round-robin groups with Sequential, Random, Random - No Repeat and Shuffle modes.
- Per-slot and global band-pass and notch filters alongside low-pass and high-pass.
- Per-slot mute/solo, Shift-click clear-all and filename selection with modifiers.
- Existing plugin identity, automation IDs and REAPER bridge retained.
- Based on Alpha 8, all 44 final alpha tests passed and beta testing completed to the user's satisfaction. Final package smoke test pending.

## Development history

## V5.1 Alpha 8 - Slot mute, solo and filename selection

Per-slot M/S with Shift-click clear-all, multi-selection, project/kit and undo persistence. Mute overrides solo; missing/empty solo slots do not restrict playback. MIDI and mapping keyboard exclude inaudible slots before RR/choke. Existing voices fade at the next block; audition bypasses M/S and retains choke behaviour. Filename clicks select with modifiers; dragging still maps samples. Condensed lane controls. Windows testing pending.

## V5.1 Alpha 7 - Filter types and waveform rendering

Added band-pass (unity peak gain) and notch to per-slot and global filters. Existing type IDs and automation unchanged. Connected waveform rendering begins at four source frames per display column; sample dots retain their existing threshold. Windows testing pending.

## V5.1 Alpha 6 Fix 1 - RR menu access

Click or right-click the RR label, or right-click the group dropdown, to access the assigned group mode. Left-click dropdown selection remains unchanged. Audio engine unchanged.

## V5.1 Alpha 6 - Advanced round-robin

Right-click the RR group dropdown to select Sequential, Random, Random - No Repeat, or Shuffle. Modes are per group and saved in projects and kits. Shuffle tracks played slots and resets the currently eligible subset when exhausted. Audition bypasses selection.

## V5.1 Alpha 4 - Choke groups

Per-slot CHOKE OFF or 1-16. Eligible note layers are collected before older group voices receive the existing 3 ms termination fade. MIDI, mapping keyboard and audition participate. Groups are instance-local and use current slot assignments. Clear/replace resets group; snapshots and XML retain it. Existing projects default OFF. At voice-pool capacity a fading voice may be reused early. Windows build and host testing pending.

## V5.1 Alpha 3 Fix 2 - source-length-independent waveform zoom

Dynamic minimum view of 32 source frames (or full source if shorter), double precision view navigation and persistence. Audio engine and marker storage unchanged. Windows testing pending.

## V5.1 Alpha 3 Fix 1 - sample-level waveform rendering

Short samples and high zoom use connected sample points, with dots at six or more pixels per frame. Existing overview rendering and playback are unchanged.

## V5.1 Alpha 2 - Independent loops

- Independent graphical LS/LE markers, strict zero snap, continuous and sustain modes.
- Legacy loops default to full trimmed region and continuous mode.
- Loop settings included in snapshots and state.
- Experimental: Windows build and playback tests pending.

## V5.1 Alpha 1 Fix 1 - Strict snap (pending host tests)

- Graphical trim edits affect only the current slot.
- Strict shared zero crossings across all channels; no free-movement fallback.
- Playback engine unchanged.

## V5.1 Alpha 1 - Graphical zero-crossing snap (unvalidated)

- Optional SNAP ZERO toggle, off for older projects.
- Graphical trim dragging only; bounded stereo-aware search.
- V5.0.2 playback engine retained.

# Release notes

## V5.0.2 Alpha 1 - Anti-click preview (unvalidated)

- 3 ms forced termination fade using spare engine voices; hard steal fallback at capacity.
- 3 ms non-looping endpoint fade, capped at half playback duration; very short regions bypass.
- Minimum 3 ms MIDI and audition release; longer release and one-shot behaviour retained.
- No GUI, parameter or state format changes. Windows build and host testing pending.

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

## V5.1 Alpha 3
- Import valid infinite forward integer WAV smpl loops on fresh sample loads and REAPER imports when fully within trim. Saved state and recovery are unchanged.


## V5.1 Alpha 5 preview
Sequential round-robin groups OFF/1-16. One eligible slot per group per mapped note, in slot order; ungrouped layers remain active. Selection precedes choking. Audition bypasses round-robin. Cursors are instance-local and reset on prepare or state load.
