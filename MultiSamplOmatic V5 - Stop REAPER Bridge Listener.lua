-- Stops the MultiSamplOmatic REAPER Bridge Listener.
-- Find the folder the plug-in uses (JUCE's application data folder on each system).
local system = reaper.GetOS()
local isWindows = system:match("^Win") ~= nil
local base = os.getenv(isWindows and "APPDATA" or "HOME")
if not base or base == "" then
  reaper.ShowMessageBox("Could not locate your user folder.", "MultiSamplOmatic Bridge", 0)
  return
end
local folder
if isWindows then
  folder = base .. "\\MultiSamplOmaticV4"
elseif system:match("OSX") or system:match("macOS") then
  folder = base .. "/Library/MultiSamplOmaticV4"
else
  folder = base .. "/.config/MultiSamplOmaticV4" -- Linux
end
local sep = isWindows and "\\" or "/"
local path = folder .. sep .. "stop_listener.txt"
local f = io.open(path, "w")
if f then f:write("STOP\n"); f:close() end
reaper.ShowConsoleMsg("MultiSamplOmatic Bridge: stop requested.\n")
