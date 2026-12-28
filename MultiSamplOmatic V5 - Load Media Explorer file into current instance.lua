-- MultiSamplOmatic V5 - Load Media Explorer file into current instance
-- Loads the selected Media Explorer files into the MultiSamplomatic window you
-- last used, starting at the selected slot. The bridge listener is not needed.
-- Loading several files at once needs the js_ReaScriptAPI extension (ReaPack).
-- Without it, the last previewed file is loaded.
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

local audio = { wav = true, aif = true, aiff = true, flac = true, ogg = true, mp3 = true }
local function extensionOf(p) return (p:match("%.([^%.\\/]+)$") or ""):lower() end

-- The files selected in the Media Explorer (needs js_ReaScriptAPI).
local function selectedFiles()
  if not (reaper.JS_ListView_ListAllSelItems and reaper.JS_Window_FindChildByID) then return {} end
  local explorer = reaper.OpenMediaExplorer("", false)
  if not explorer then return {} end
  local list = reaper.JS_Window_FindChildByID(explorer, 1001)
  if not list then return {} end
  local count, indexes = reaper.JS_ListView_ListAllSelItems(list)
  if not count or count < 1 then return {} end
  local pathBox = reaper.JS_Window_FindChildByID(explorer, 1002)
  local directory = pathBox and reaper.JS_Window_GetTitle(pathBox) or ""

  local rows = {}
  for index in indexes:gmatch("[^,]+") do rows[#rows + 1] = tonumber(index) end

  -- Full path for one row, or nil if it can't be worked out from what is shown.
  local function resolve(row)
    local shown = reaper.JS_ListView_GetItemText(list, row, 0)
    local kind = reaper.JS_ListView_GetItemText(list, row, 3)
    if not shown or shown == "" then return nil end
    local names = { shown }
    if kind and kind ~= "" then names[#names + 1] = shown .. "." .. kind end
    for _, n in ipairs(names) do
      for _, p in ipairs({ n, directory .. sep .. n }) do
        if audio[extensionOf(p)] and reaper.file_exists(p) then return p end
      end
    end
  end

  local found, unresolved = {}, false
  for i, row in ipairs(rows) do
    found[i] = resolve(row)
    if not found[i] then unresolved = true end
  end

  -- Databases and search results show names only: turn on "full path" briefly.
  if unresolved and reaper.JS_Window_OnCommand then
    local function isOn(command) return reaper.GetToggleCommandStateEx(32063, command) == 1 end
    local function toggle(command) reaper.JS_Window_OnCommand(explorer, command) end
    local leading, full = isOn(42134), isOn(42026)
    if leading then toggle(42134) end
    if not full then toggle(42026) end
    for i, row in ipairs(rows) do found[i] = found[i] or resolve(row) end
    if not full then toggle(42026) end
    if leading then toggle(42134) end
  end

  local files = {}
  for i = 1, #rows do files[#files + 1] = found[i] end -- folders and other files drop out
  return files
end

local files = selectedFiles()
if #files == 0 then
  -- Fall back to the last previewed file.
  if not reaper.MediaExplorerGetLastPlayedFileInfo then
    say("This script needs a newer version of REAPER.") return
  end
  local ok, path = reaper.MediaExplorerGetLastPlayedFileInfo()
  if ok and path and path ~= "" and reaper.file_exists(path) and audio[extensionOf(path)] then
    files = { path }
  else
    local hint = "Click a sample in the Media Explorer so that it plays, then run this again."
    if not reaper.JS_ListView_ListAllSelItems then
      hint = hint .. "\n\nTo load several files at once, install js_ReaScriptAPI from ReaPack and restart REAPER."
    end
    say(hint) return
  end
end
local path = files[1]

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
  if slot + #files > 128 then
    say("Not enough slots: " .. #files .. " files from slot " .. (slot + 1) .. " would go past slot 128.") return
  end
  reaper.RecursiveCreateDirectory(folder, 0)
  local temp = folder .. sep .. "reaper_import_explorer.tmp"
  local f = io.open(temp, "wb")
  if not f then say("Could not write the import file.") return end
  f:write("MSOM_IMPORT_MULTI_V1\n", tostring(#files), "\n")
  -- Start 0 and a very large end mean "the whole file".
  for i, file in ipairs(files) do f:write(tostring(slot + i - 1), "\n0\n86400\n", file, "\n") end
  f:close()
  os.remove(outputPath)
  if not os.rename(temp, outputPath) then say("Could not write the import file.") return end
  after(3, function()
    if reaper.file_exists(outputPath) then
      os.remove(outputPath)
      say("MultiSamplomatic did not pick up the files. Check that its window is open, then try again.")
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
