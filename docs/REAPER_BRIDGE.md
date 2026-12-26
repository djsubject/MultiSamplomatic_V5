# REAPER bridge

The bridge is optional. Ordinary sample loading, drag-and-drop and MIDI triggering work without it.

1. Keep the extracted Lua scripts in a permanent folder.
2. In REAPER, open **Actions > Show action list**.
3. Use **ReaScript > Load** to add:
   - `MultiSamplOmatic V5 - Start REAPER Bridge Listener.lua`
   - `MultiSamplOmatic V5 - Stop REAPER Bridge Listener.lua`
4. Run the Start action once per REAPER session. The ReaScript console reports when the listener starts.
5. Select one audio item or multiple normal audio items in Arrange. Focus the intended sampler instance and destination slot; click **Import from REAPER** or **Import Multiple** as appropriate.
6. If Smart Import detects altered pitch/rate/stretch, choose render, original source or cancel. Wait for the import to complete before requesting another or switching instances.
7. To stop the listener, run the Stop action.

The legacy standalone **Import selected Arrange item** Lua script is also supplied. For the current Smart Import workflow use the listener and plug-in buttons.

The script filenames now say V5, but the `MultiSamplOmaticV4` communication folder keeps its old name intentionally. Do not rename the protocol or simultaneously run more than one listener.

**Media management:** original imports reference source files and trim ranges. Rendered imports are kept with project media, with a MultiSamplomatic-prefixed filename. Back up the files; REAPER project-directory cleanup can consider the sampler's media unused when no Arrange item references it. The bridge does not embed audio in the plug-in state.

The bridge is written for Windows, macOS (`~/Library/MultiSamplOmaticV4`) and Linux (`~/.config/MultiSamplOmaticV4`), and has been tested on Windows (`%APPDATA%\MultiSamplOmaticV4`) and Linux. macOS is untested. See the [illustrated user manual](MultiSamplomatic_V5.2.0_User_Manual.pdf) for detailed examples and limitations.
