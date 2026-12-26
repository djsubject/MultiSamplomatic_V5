-- MultiSamplOmatic REAPER Bridge Listener
-- Run once from REAPER's Action List. It stays active and listens for requests
-- from the plug-in's Import from REAPER button.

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

reaper.RecursiveCreateDirectory(folder, 0)
local requestPath = folder .. sep .. "reaper_import_request.txt"
local outputTemp = folder .. sep .. "reaper_import.tmp"
local outputPath = folder .. sep .. "reaper_import.txt"
local readyPath = folder .. sep .. "listener_ready.txt"
local heartbeatPath = folder .. sep .. "listener_heartbeat.txt"
local stopPath = folder .. sep .. "stop_listener.txt"

local f=io.open(requestPath,"w")
if f then f:write("MSOM_REQUEST_V1\n"); f:close() end
