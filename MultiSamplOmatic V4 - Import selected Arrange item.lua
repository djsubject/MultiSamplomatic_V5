-- MultiSamplOmatic REAPER Bridge Listener
-- Run once from REAPER's Action List. It stays active and listens for requests
-- from the plug-in's Import from REAPER button.

local appData = os.getenv("APPDATA")
if not appData or appData == "" then
  reaper.ShowMessageBox("Could not locate the Windows AppData folder.", "MultiSamplOmatic Bridge", 0)
  return
end

local folder = appData .. "\\MultiSamplOmaticV4"
reaper.RecursiveCreateDirectory(folder, 0)
local requestPath = folder .. "\\reaper_import_request.txt"
local outputTemp = folder .. "\\reaper_import.tmp"
local outputPath = folder .. "\\reaper_import.txt"
local readyPath = folder .. "\\listener_ready.txt"
local heartbeatPath = folder .. "\\listener_heartbeat.txt"
local stopPath = folder .. "\\stop_listener.txt"

local f=io.open(requestPath,"w")
if f then f:write("MSOM_REQUEST_V1\n"); f:close() end
