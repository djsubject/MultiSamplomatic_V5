-- MultiSamplOmatic V5 - Load Media Explorer selection into current instance
-- Loads only the part highlighted in the Media Explorer into the selected slot
-- of the MultiSamplomatic window you last used. The bridge listener is not needed.
-- Load this script into the Media Explorer section of the Action List.

local TITLE = "MultiSamplOmatic"
local PLUGIN = "MultiSamplomatic V5"

local function say(text) reaper.ShowMessageBox(text, TITLE, 0) end

-- Same folder the plug-in watches.
local system = reaper.GetOS()
local isWindows = system:match("^Win") ~= nil
local base = os.getenv(isWindows and "APPDATA" or "HOME")
if not base or base == "" then say("Could not locate your user folder.") return end
local sep = isWindows and "\\" or "/"
local folder
if isWindows then folder = base .. "\\MultiSamplOmaticV4"
elseif system:match("OSX") or system:match("macOS") then folder = base .. "/Library/MultiSamplOmaticV4"
else folder = base .. "/.config/MultiSamplOmaticV4" end

-- The file last previewed in the Media Explorer.
if not reaper.MediaExplorerGetLastPlayedFileInfo then
  say("This script needs a newer version of REAPER.") return
end
local ok, path, _, selStart, selEnd = reaper.MediaExplorerGetLastPlayedFileInfo()
if not ok or not path or path == "" or not reaper.file_exists(path) then
  say("Click a sample in the Media Explorer so that it plays, then run this again.") return
end
local ext = (path:match("%.([^%.\\/]+)$") or ""):lower()
local audio = { wav = true, aif = true, aiff = true, flac = true, ogg = true, mp3 = true }
if not audio[ext] then say("That file type can't be loaded:\n" .. path) return end

-- The highlight arrives as a fraction of the file (0 to 1); turn it into seconds.
selStart, selEnd = tonumber(selStart) or 0, tonumber(selEnd) or 0
if selEnd <= selStart or (selStart <= 0 and selEnd >= 1) then
  say("Highlight part of the sample in the Media Explorer, play it, then run this again.") return
end
if selStart < 0 or selEnd > 1.001 then
  say("Unexpected highlight values: " .. selStart .. " to " .. selEnd) return
end
local source = reaper.PCM_Source_CreateFromFile(path)
local length = source and reaper.GetMediaSourceLength(source) or 0
if source then reaper.PCM_Source_Destroy(source) end
if length <= 0 then say("Could not read the length of that file.") return end
local fromSeconds, toSeconds = selStart * length, math.min(selEnd, 1) * length

local function isSampler(track, fx)
  local ok2, name = reaper.TrackFX_GetNamedConfigParm(track, fx, "fx_name")
  if not ok2 or name == "" then
    local _, shown = reaper.TrackFX_GetFXName(track, fx, "")
    name = shown
  end
  return name ~= nil and name:lower():find(PLUGIN:lower(), 1, true) ~= nil
end

-- Every MultiSamplomatic in every open project tab.
local function findSamplers()
  local found, p = {}, 0
  while true do
    local project = reaper.EnumProjects(p)
    if not project then break end
    local tracks = { reaper.GetMasterTrack(project) }
    for i = 0, reaper.CountTracks(project) - 1 do tracks[#tracks + 1] = reaper.GetTrack(project, i) end
    for _, track in ipairs(tracks) do
      for i = 0, reaper.TrackFX_GetCount(track) - 1 do
        if isSampler(track, i) then found[#found + 1] = { track = track, fx = i } end
      end
      for i = 0, reaper.TrackFX_GetRecCount(track) - 1 do
        local fx = 0x1000000 + i
        if isSampler(track, fx) then found[#found + 1] = { track = track, fx = fx } end
      end
    end
    p = p + 1
  end
  return found
end

local function isOpen(s) return reaper.TrackFX_GetOpen(s.track, s.fx) end

-- Only one window may be open, or the wrong instance could take the sample.
local function closeOthers(target)
  for _, s in ipairs(findSamplers()) do
    if not (s.track == target.track and s.fx == target.fx) and isOpen(s) then
      reaper.TrackFX_Show(s.track, s.fx, 2)
      reaper.TrackFX_SetOpen(s.track, s.fx, false)
    end
  end
end

local function after(seconds, fn)
  local due = reaper.time_precise() + seconds
  local function wait()
    if reaper.time_precise() < due then reaper.defer(wait) else fn() end
  end
  reaper.defer(wait)
end

local outputPath = folder .. sep .. "reaper_import.txt"

local function send(slot)
  reaper.RecursiveCreateDirectory(folder, 0)
  local temp = folder .. sep .. "reaper_import_explorer.tmp"
  local f = io.open(temp, "wb")
  if not f then say("Could not write the import file.") return end
  f:write("MSOM_IMPORT_MULTI_V1\n1\n", tostring(slot), "\n", string.format("%.6f\n%.6f\n", fromSeconds, toSeconds), path, "\n")
  f:close()
  os.remove(outputPath)
  if not os.rename(temp, outputPath) then say("Could not write the import file.") return end
  after(3, function()
    if reaper.file_exists(outputPath) then
      os.remove(outputPath)
      say("MultiSamplomatic did not pick up the sample. Check that its window is open, then try again.")
    end
  end)
end

-- The focused (or last focused) FX window, if it is a MultiSamplomatic.
local function focused()
  local result, trackNumber, _, fx = reaper.GetFocusedFX2()
  if result & 1 == 0 then return nil end
  local track = trackNumber == 0 and reaper.GetMasterTrack(0) or reaper.GetTrack(0, trackNumber - 1)
  if not track or not isSampler(track, fx) then return nil end
  local s = { track = track, fx = fx }
  if not isOpen(s) then return nil end
  return s
end

local target = focused()
if not target then
  local open = {}
  for _, s in ipairs(findSamplers()) do if isOpen(s) then open[#open + 1] = s end end
  if #open == 1 then target = open[1]
  elseif #open == 0 then say("Open a MultiSamplomatic window, click the slot you want, then run this again.") return
  else say("Several MultiSamplomatic windows are open. Click the one you want, then run this again.") return end
end

closeOthers(target)
after(0.3, function()
  local f = io.open(folder .. sep .. "active_slot.txt", "r")
  local slot = f and tonumber(f:read("*l"))
  if f then f:close() end
  if not slot or slot < 0 or slot > 127 then say("Click a slot in MultiSamplomatic, then run this again.") return end
  send(slot)
end)
