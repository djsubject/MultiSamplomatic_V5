# V5.1.0 smoke test

Final package smoke test pending. Use project copies and retain Alpha 8 as fallback.

- [ ] Compile, install only one bundle, rescan and confirm version 5.1.0 and unchanged product/vendor.
- [ ] Open existing V4/V5 projects; verify audio, mapping, routing and automation.
- [ ] Test trim, reverse, ADSR, velocity, loop/crossfade and audition.
- [ ] Test overlapping zones, velocity layers, Alt+Drag and undo/redo.
- [ ] Test CC7/10, filter CC and host automation.
- [ ] Test the sustain pedal (CC64) with loops, repeated notes and transport stop; verify no hanging notes.
- [ ] Test multiple instances and separate outputs.
- [ ] Save/reopen project and reference-only kit; load legacy kit.
- [ ] Move a sample, reopen project, confirm missing settings and reference retained; recover manually.
- [ ] Recover multiple missing samples from a folder; verify undo/redo.
- [ ] Export portable kit twice; verify unique folders, shared source deduplication and filename collision protection.
- [ ] Move portable folder, make originals unavailable, reload and verify sound/settings.
- [ ] Test Compact/Classic and Windows REAPER bridge import.
- [ ] On a computer without saved settings, verify that the new window opens. Switch between the classic and the new window; verify that the project is unchanged and that size and scale are remembered.
- [ ] In the new window, compare the key map with the classic mapping panel; play the keyboard by dragging, then scroll with the right button, the middle button and the overview, and verify that scrolling plays nothing.
- [ ] In the new window, select sounds in the list and on the map, and verify that both agree; mute and solo several at once, search by name, and play with Follow keys on and off. Zoom in and verify that the map scrolls to a sound chosen in the list, and that it stays when this is turned off.
- [ ] In the new window, move and resize one and several zones, copy with Alt-drag, cancel with Esc, select with a frame, and arrange, duplicate and delete from the right-click menu; verify that one undo reverses each change and that notes of other sounds go on playing during a delete.
- [ ] In the new window, change every value of the sound panel for one and for several sounds by dragging, with Shift, with the wheel while held, and by typing; verify the bars in the list, one undo per change, and the same values in the classic window. Record Level and Pan automation from the panel in REAPER and play it back.
- [ ] In the new window, set Start, End and the loop on the waveform and by typing, with Snap to zero on and off, move the whole loop, reverse the sound, and verify the same positions and zoom in the classic window; enlarge the waveform and return with Esc. Play notes and verify that the lines follow the sound, also in a loop, reversed, transposed and in a REAPER pitch mode.
- [ ] In the new window, open a project with filter CC assignments from an earlier version and verify that they work; learn another controller, change and invert its range, remove it and undo. Drag the envelope points and the filter graph for one and several sounds, switch between a separate and a shared filter, and verify the same values in the classic window.
- [ ] In the new window, drag files and a folder from Explorer over the map at different heights and over the rest of the window; verify that the zones match the preview, change the octave in the strip, and undo. Try a damaged file and more files than there are empty slots; verify that nothing changes.
- [ ] In the new window, import several REAPER items with the listener running, without it, and with nothing selected; import from the script itself as well.
- [ ] In the new window, save, change and open kits, undo opening, export with samples and open the moved folder; locate missing files from a folder and one by one, and replace the file of a sound.
- [ ] In the new window, open the Mixer with a large kit: scroll with the wheel over the bars and verify that no value changes; drag, type and reset values of one and of several sounds, turn the wheel while a bar is held, choose outputs, groups and the round robin order, and verify one undo per change and the same values on the map and in the classic window. Select rows and change the envelope, filter and markers in the panel below the table; enlarge the waveform and return with Esc.
- [ ] In the new window, open the Live page and play with the sustain pedal: verify the voices, the pedal and the last sound. Press Stop all notes with held keys, pedal notes, a loop, a one-shot sound and a long release, in Classic and in a REAPER pitch mode; verify silence without a click and that the next notes play. Click, drag, right-click and press Delete and Ctrl+Z on this page; verify that the kit does not change.

- [ ] Verify independent loops, WAV loop import and zero snap.
- [ ] Verify choke, all RR modes, mute/solo and audition.
- [ ] Verify all four filter types and anti-click behaviour.
- [ ] Verify PITCH MODE: length kept when transposing, loops, reverse, pitch bend, undo/redo, project and kit recall; Classic unchanged.
- [ ] Verify Same as REAPER project: follows Project Settings changes, including with several project tabs open.
- [ ] Open a project saved with a REAPER pitch mode in another host; verify Classic playback and that the choice is retained.
- [ ] Play fast chords live with a small buffer in Classic and in a REAPER pitch mode; verify no crackles or hanging notes, then compare with an offline render.
