-- Stops the MultiSamplOmatic REAPER Bridge Listener.
local appData = os.getenv("APPDATA")
if not appData or appData == "" then
  reaper.ShowMessageBox("Could not locate the Windows AppData folder.", "MultiSamplOmatic Bridge", 0)
  return
end
local path = appData .. "\\MultiSamplOmaticV4\\stop_listener.txt"
local f = io.open(path, "w")
if f then f:write("STOP\n"); f:close() end
reaper.ShowConsoleMsg("MultiSamplOmatic Bridge: stop requested.\n")
