# Known limitations

- The core VST3 has been extensively tested by the original user on Windows/REAPER. Other hosts and macOS need practical testing. On Linux, community builds of 5.1 and 5.2 exist; 5.3 is not yet verified there. The REAPER bridge is written for Windows, macOS and Linux, and has been tested on Windows and Linux. macOS is untested.
- Projects and reference-only kits reference external audio paths. Portable kits copy available source files into a companion folder; missing references remain external. Move the whole portable kit folder together. Folder recovery is filename-based, not audio fingerprinting.
- Host automation belongs to a numbered slot, not the audio file. Deleting a slot and shifting later slots may change which audio a slot's automation affects.
- Avoid simultaneous MIDI CC and host automation of the same parameter unless that interaction is intentional. A host envelope can override or restore an edited value.
- Looping repeats the independent loop region within START–END. Crossfade can reduce discontinuities, but cannot guarantee a seamless transition for every sound. It changes the repeat period and may alter the perceived pitch on extremely short loops.
- Audition release can also release MIDI voices associated with the same slot; unrelated slots are not intended to be affected.
- Length-preserving pitch modes use REAPER's own pitch shifters and are unavailable in other hosts, where notes play in Classic mode. Each transposed note costs extra CPU, mostly when it starts, and up to about 8 MB of memory per voice with the élastique Pro modes. Large live chords may need a larger audio buffer or a lighter mode; see CPU use in the [feature guide](V5.1_FEATURE_GUIDE.md). The pitch shifter reads slightly ahead, so on note-off a Sustain loop may already have repeated once more than the playback position suggests.
- Time-stretch and length-preserving pitch need REAPER. Metadata-based root note import is not part of this release.
- Piano roll note names refresh when the MIDI editor is reopened.
- Windows Smart Import can render REAPER item pitch/rate/stretch with Glue. Take FX and fades are not baked by the normal original-source workflow. Named rendered files must be retained; directory cleanup may not recognise plug-in media references. File locks may prevent redundant peak-cache cleanup.
- Host-owned parameters such as wet, bypass or delta are separate from the sampler's 516 automation parameters.

See the user manual for operation and troubleshooting.

- 5.3, Low CPU note start on: with many KEEP LENGTH notes held at once (13 or more seen in testing; 16 is the design limit), extra notes may change length. Turn the option off to avoid this.
