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

-- A ready marker can survive a REAPER crash. Only treat it as a live
-- listener when its heartbeat was refreshed recently.
if reaper.file_exists(readyPath) then
  local stampFile = io.open(heartbeatPath, "r")
  local stamp = stampFile and tonumber(stampFile:read("*l")) or nil
  if stampFile then stampFile:close() end
  if stamp and (os.time() - stamp) <= 5 then
    reaper.ShowMessageBox("The MultiSamplOmatic REAPER Bridge Listener is already running.", "MultiSamplOmatic Bridge", 0)
    return
  end
  os.remove(readyPath)
  os.remove(heartbeatPath)
end

-- A previous stop request can also survive an abnormal shutdown.
os.remove(stopPath)

local ready = io.open(readyPath, "w")
if ready then ready:write("READY\n"); ready:close() end
local function heartbeat()
  local f = io.open(heartbeatPath, "w")
  if f then f:write(tostring(os.time()), "\n"); f:close() end
end
heartbeat()

-- Set to true to see a console message after every successful import.
-- Problems are always reported, whatever this is set to.
local showSuccess = false

local function report(text)
  reaper.ShowConsoleMsg("MultiSamplOmatic Bridge: " .. text .. "\n")
end

-- Render on an isolated temporary track; never glue the original item.
local function render(entry)
  local r = reaper
  local ok, chunk = r.GetItemStateChunk(entry.item, '', false)
  if not ok then error('Cannot copy item state') end
  -- New identities for copied item/takes/FX.
  chunk = chunk:gsub('([\r\n]%s*[%w_]*GUID%s+){[^}]+}', function(prefix) return prefix .. r.genGuid() end)
  local track
  r.PreventUIRefresh(1)
  local success, result = xpcall(function()
    local n = r.CountTracks(0)
    r.InsertTrackAtIndex(n, false)
    track = r.GetTrack(0, n)
    local copy = r.AddMediaItemToTrack(track)
    if not r.SetItemStateChunk(copy, chunk, false) then error('Cannot restore temporary item') end
    local take = r.GetActiveTake(copy)
    if not take then error('Temporary take missing') end
    for i = r.TakeFX_GetCount(take)-1, 0, -1 do r.TakeFX_Delete(take,i) end
    for _, key in ipairs({'D_FADEINLEN','D_FADEOUTLEN','D_FADEINLEN_AUTO','D_FADEOUTLEN_AUTO'}) do r.SetMediaItemInfo_Value(copy,key,0) end
    r.SetMediaItemInfo_Value(copy,'D_VOL',1)
    r.SetMediaItemInfo_Value(copy,'B_MUTE',0)
    r.SetMediaItemTakeInfo_Value(take,'D_VOL',1)
    r.SetMediaItemTakeInfo_Value(take,'D_PAN',0)
    r.SelectAllMediaItems(0,false)
    r.SetMediaItemSelected(copy,true)
    r.Main_OnCommand(41588,0) -- Glue items, ignoring time selection
    local glued = r.GetTrackMediaItem(track,0)
    local gt = glued and r.GetActiveTake(glued)
    local src = gt and r.GetMediaItemTake_Source(gt)
    local path = src and r.GetMediaSourceFileName(src,'')
    if not path or path == '' or path == entry.path or not r.file_exists(path) then error('Glue did not create a new file') end
    local dir, ext = path:match('^(.*[\\/])[^\\/]+(%.[^%.\\/]+)$')
    if not dir then error('Cannot determine rendered file location') end
    local base = (entry.path:match('[^\\/]+$') or 'sample'):gsub('%.[^%.]+$','')
    local dest, i
    i=1
    repeat dest=dir .. 'MultiSamplomatic_' .. base .. string.format('_%03d',i) .. ext; i=i+1 until not r.file_exists(dest)
    -- Capture the exact cache path while the Glue source is still alive.
    local peakPath
    if r.GetPeakFileName then
      local okPeak, name = pcall(r.GetPeakFileName, path, '')
      if okPeak and type(name)=='string' and name:lower():match('%.reapeaks$') then peakPath=name end
    end
    return {path=dest,gluePath=path,peakPath=peakPath,start=0,finish=r.GetMediaItemInfo_Value(glued,'D_LENGTH')}
  end, debug.traceback)
  if track then r.DeleteTrack(track) end
  r.PreventUIRefresh(-1)
  if not success then error(result) end
  -- Release the temporary item before touching its newly generated file.
  local path, dest = result.gluePath, result.path
  if r.file_exists(dest) then error('Named render already exists') end
  local renamed = os.rename(path,dest)
  if not renamed then
    -- Windows may retain the Glue source in its media cache. Keep the
    -- original on any copy failure; only remove after a complete copy.
    local input = assert(io.open(path,'rb'))
    local expected = input:seek('end')
    input:seek('set',0)
    local output = io.open(dest,'wb')
    if not output then input:close(); error('Cannot create named render') end
    local bytes = 0
    local copied, err = pcall(function()
      while true do
        local data, readError = input:read(65536)
        if not data then if readError then error(readError) end; break end
        assert(output:write(data)); bytes = bytes + #data
      end
    end)
    input:close(); local closed=output:close()
    if not copied or not closed or not expected or bytes ~= expected or bytes == 0 then
      os.remove(dest); error(tostring(err or 'Incomplete render copy'))
    end
    local check = io.open(dest,'rb')
    local size = check and check:seek('end')
    if check then check:close() end
    if size ~= expected then os.remove(dest); error('Render copy size mismatch') end
    if not os.remove(path) then report('Glue file retained (possibly locked): ' .. path) end
  end
  -- Only clean the cache of the newly generated, now absent Glue file.
  -- Do not enumerate or delete other peak files in the project.
  if not r.file_exists(path) then
    local peak = result.peakPath
    if peak and r.file_exists(peak) then
      if not os.remove(peak) then report('Glue peak retained (possibly locked): ' .. peak) end
    end
    -- Default adjacent cache naming, including when API is unavailable.
    local adjacent = path .. '.reapeaks'
    if adjacent ~= peak and r.file_exists(adjacent) then
      if not os.remove(adjacent) then report('Glue peak retained (possibly locked): ' .. adjacent) end
    end
  end
  result.peakPath = nil
  result.gluePath = nil
  return result
end

local function importItems(single)
  local activeFile = io.open(folder .. sep .. "active_slot.txt", "r")
  if not activeFile then report('No active slot'); return end
  local slot=tonumber(activeFile:read('*l')); activeFile:close()
  local count=reaper.CountSelectedMediaItems(0)
  if not slot or slot<0 or slot>127 or count<1 or count>128-slot or (single and count~=1) then report('Invalid selection or insufficient slots'); return end
  local items={}
  for i=0,count-1 do
    local item=reaper.GetSelectedMediaItem(0,i)
    local take=reaper.GetActiveTake(item)
    if not take or reaper.TakeIsMIDI(take) then report('Audio items only'); return end
    local src=reaper.GetMediaItemTake_Source(take)
    local path=src and reaper.GetMediaSourceFileName(src,'')
    if not path or path=='' or path:find('[\r\n]') then report('Unsupported source'); return end
    local rate=reaper.GetMediaItemTakeInfo_Value(take,'D_PLAYRATE')
    local offset=reaper.GetMediaItemTakeInfo_Value(take,'D_STARTOFFS')
    local len=reaper.GetMediaItemInfo_Value(item,'D_LENGTH')
    local markers=reaper.GetTakeNumStretchMarkers(take)
    local pitch=reaper.GetMediaItemTakeInfo_Value(take,'D_PITCH')
    if rate<=0 or offset<0 or len<=0 then report('Invalid source timing'); return end
    if reaper.GetMediaItemTakeInfo_Value(take,'B_REVERSE')~=0 then report('Reverse items unsupported'); return end
    local finish=offset+len*rate
    local sourceLength, beats=reaper.GetMediaSourceLength(src)
    local canOriginal=markers==0 and not beats and finish<=sourceLength+0.00001
    local preserve=reaper.GetMediaItemTakeInfo_Value(take,'B_PPITCH')~=0
    local changed=math.abs(rate-1)>0.000001 or markers>0 or math.abs(pitch)>0.000001
    if not changed and not canOriginal then report('Unsupported loop or source range'); return end
    -- The sampler can hold these itself: speed 25% to 400%, pitch within 24 semitones.
    local total=preserve and pitch or pitch+12*math.log(rate)/math.log(2)
    local canKeep=canOriginal and rate>=0.25 and rate<=4 and math.abs(total)<=24
    items[#items+1]={item=item,path=path,start=offset,finish=finish,changed=changed,canKeep=canKeep,
      rate=rate,pitch=pitch,preserve=preserve,order=i}
  end
  table.sort(items,function(a,b) local x=reaper.GetMediaItemInfo_Value(a.item,'D_POSITION'); local y=reaper.GetMediaItemInfo_Value(b.item,'D_POSITION'); return x<y or (x==y and a.order<b.order) end)
  local all
  for _,e in ipairs(items) do
    if e.changed then
      local choice=all
      if not choice then
        if e.canKeep then
          choice=reaper.ShowMessageBox('Pitch or time-stretch detected:\n'..e.path..'\n\nYes: Keep settings (original file, speed and pitch stay adjustable)\nNo: Render and import (baked into a new file)\nCancel: Cancel entire import','MultiSamplomatic Smart Import',3)
          if choice==2 then return end
          if count>1 and reaper.ShowMessageBox('Apply this choice to all remaining changed items?','MultiSamplomatic',4)==6 then all=choice end
        else
          if reaper.ShowMessageBox('This item can only be rendered (stretch markers, loop, or out of range):\n'..e.path..'\n\nOK: Render and import\nCancel: Cancel entire import','MultiSamplomatic Smart Import',1)==2 then return end
          choice=7
        end
      end
      e.keep=choice==6 and e.canKeep
      e.render=not e.keep
    end
  end
  local needsRender=false
  for _,e in ipairs(items) do if e.render then needsRender=true end end
  if needsRender then
    reaper.Undo_BeginBlock2(0)
    local ok,err=xpcall(function()
      for _,e in ipairs(items) do if e.render then local result=render(e); e.path=result.path; e.start=result.start; e.finish=result.finish end end
    end,debug.traceback)
    reaper.SelectAllMediaItems(0,false)
    for _,e in ipairs(items) do reaper.SetMediaItemSelected(e.item,true) end
    reaper.Undo_EndBlock2(0,'MultiSamplomatic: prepare rendered samples',-1)
    reaper.UpdateArrange()
    if not ok then report(err); reaper.ShowMessageBox('Render failed. No samples imported. See REAPER console.','MultiSamplomatic',0); return end
  end
  local out=io.open(outputTemp,'w')
  if not out then report('Cannot write import'); return end
  -- The longer format is only used when settings are kept, so 5.2 still understands the rest.
  local anyKept=false
  for _,e in ipairs(items) do if e.keep then anyKept=true end end
  out:write(anyKept and 'MSOM_IMPORT_MULTI_V2\n' or 'MSOM_IMPORT_MULTI_V1\n',#items,'\n')
  for i,e in ipairs(items) do
    out:write(string.format('%d\n%.12f\n%.12f\n%s\n',slot+i-1,e.start,e.finish,e.path))
    if anyKept then
      out:write(string.format('%.12f\n%.12f\n%d\n',e.rate,e.pitch,e.keep and (e.preserve and 1 or 0) or -1))
    end
  end
  out:close(); os.remove(outputPath)
  local ok,err=os.rename(outputTemp,outputPath)
  if not ok then report(tostring(err)); return end
  if showSuccess then report('Queued '..#items..' items') end
end
local function importSelectedItem() importItems(true) end
local function importMultipleItems() importItems(false) end

local function loop()
  heartbeat()
  if reaper.file_exists(stopPath) then
    os.remove(stopPath)
    report("listener stopped.")
    os.remove(readyPath)
    os.remove(heartbeatPath)
    return
  end
  if reaper.file_exists(requestPath) then
    local f = io.open(requestPath, "r")
    if f then
      -- The plug-in writes Windows line endings, so trim the stray CR elsewhere.
      local token = (f:read("*l") or ""):gsub("%s+$", "")
      f:close()
      os.remove(requestPath)
      if token == "MSOM_REQUEST_V1" then importSelectedItem() elseif token == "MSOM_REQUEST_MULTI_V1" then importMultipleItems() end
    end
  end
  reaper.defer(loop)
end

reaper.atexit(function() os.remove(readyPath); os.remove(heartbeatPath) end)
report("listener started. Use Import from REAPER or Import Multiple in MultiSamplOmatic.")
loop()
