# Release 1 smoke test

This checklist validates a newly built bundle before public distribution. The release source itself is unchanged from the user-tested V5 Beta 2A. The following is a proposed new build checklist, not a record of results for this package.

- [ ] Extract in a new directory. Configure and compile the VST3.
- [ ] Confirm REAPER recognises **MultiSamplomatic V5 (Subject Audio)**.
- [ ] Close the host, back up/remove the previous bundle outside scanned folders, and install Release 1 alone.
- [ ] Open copies of saved V4 and V5 projects. Check sample paths, routing, state and automation.
- [ ] Load files, trigger a few notes and verify reverse, trim, one-shot, ADSR and velocity depth/invert.
- [ ] Test held looping with XFADE at zero and non-zero; release the note and audition.
- [ ] Verify key zones, velocity layers, Alt+Drag copy, multi-select and undo/redo.
- [ ] Verify master CC7/10 and one learned filter CC plus host automation, including slot grouping.
- [ ] Check different stereo outputs and simultaneous multi-instance playback.
- [ ] Save/reopen project and kit, including source-file waveform view.
- [ ] Check Compact/Classic layout, resizing, and actual monitor scaling.
- [ ] Windows: start the bridge, import a trimmed item and multiple items; test Smart Import render/source/cancel and stop it.

For a new platform, additionally test architecture, plug-in scanning, keyboard/mouse focus, drag/drop, audio-file format support, GUI scaling and repeated open/close. Treat the REAPER bridge as unsupported outside Windows until ported and tested.

Keep the known-good Beta 2A as a fallback. Use a copy of your production project for migration tests.
