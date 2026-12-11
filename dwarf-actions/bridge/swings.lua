--@ module = true
local LIMIT=8
local CAPTURE_MS=550
local RETRY_MS=4000
local CAPTURE_GAP_MS=650
local WORK_GRACE_MS=900
local probe

function new()
    return {cache={},retry={},order=0,next_capture=0,captured=0}
end

local function load_probe()
    if probe then return probe end
    local script=assert(dfhack.findScript('dwarf-actions')):gsub('\\','/')
    local path=script:match('^(.*)/')..'/internal/dwarf-actions/dwarf-actions-native.dll'
    local open,err=package.loadlib(path,'luaopen_dwarf_actions_native')
    assert(open,err)
    local loaded=open()
    assert(loaded and loaded.version=='0.2.0-playtest.2-5317','Swing capture version mismatch')
    probe=loaded
    return probe
end

function stop(state)
    if state.pending and probe then probe.stop() end
    state.pending=nil
end

local function appearance(unit)
    local result={}
    for x=0,2 do
        for y=0,1 do result[#result+1]=unit.texpos[x][y] end
    end
    return table.concat(result,',')
end

function matching_atlas(state,unit,tool)
    local entry=state.cache[unit.id]
    if entry and entry.tool==tool and entry.appearance==appearance(unit) then return entry.texpos end
end

local function capture_slot(state,id,now,replace)
    if state.cache[id] then return true end
    local count,victim=0,nil
    for other,entry in pairs(state.cache) do
        count=count+1
        if (not replace or not entry.last_active or now-entry.last_active>=WORK_GRACE_MS) and
            (not victim or entry.order<state.cache[victim].order) then victim=other end
    end
    if count<LIMIT then return true end
    return victim~=nil,victim
end

local function cache_capture(state,bridge,capture,victim,now)
    assert(probe.stop(),'Could not stop appearance capture')
    local unit=df.unit.find(capture.id)
    assert(unit and select(2,df.sizeof(unit))==capture.address,'Dwarf disappeared during capture')
    local same_tool=false
    for _,entry in ipairs(unit.inventory) do
        if entry.mode==df.inv_item_role_type.Weapon and entry.item.id==capture.tool then same_tool=true;break end
    end
    assert(same_tool,'Worker changed tools during capture')
    local folder=dfhack.getConfigPath()..'/dwarf-actions-swings'
    dfhack.filesystem.mkdir(folder)
    local path=folder..'/pending.tga'
    local build=bridge.targeted_swings and assert(probe.build_targeted_swing) or probe.build
    local metadata=build(path,capture.kind)
    assert(metadata.ok and metadata.kind==capture.kind and metadata.exact_rest_match,
        metadata.error or 'Captured appearance changed')
    local file=assert(io.open(path,'rb'))
    local pixels=file:read('*a')
    file:close()
    os.remove(path)
    local center=unit.texpos[metadata.anchor_x][metadata.anchor_y]
    assert(center>0 and bridge.swing_atlas(capture.id,center,pixels,victim or -1),'Renderer rejected the appearance')
    if victim then state.cache[victim]=nil end
    state.order=state.order+1
    state.cache[capture.id]={tool=capture.tool,appearance=appearance(unit),texpos=center,order=state.order,
        hand=metadata.hand,last_active=capture.active and now or nil}
    state.retry[capture.id]=nil
    state.captured=state.captured+1
end

local function start_capture(state,candidate,unit,now)
    local loaded,result=pcall(load_probe)
    if not loaded then
        state.unavailable=true
        state.last_error=tostring(result)
        return
    end
    local address=select(2,df.sizeof(unit))
    local capture=result.capture(address)
    if not capture.ok then
        state.next_capture=now+RETRY_MS
        state.last_error=capture.error
        return
    end
    state.pending={id=candidate.id,kind=candidate.kind,tool=candidate.tool,address=address,started=now}
    unit.flags4.any_texture_must_be_refreshed=true
end

function update(state,bridge,candidates)
    local now=dfhack.getTickCount()
    local pending_candidate
    for _,candidate in ipairs(candidates) do
        local entry=state.cache[candidate.id]
        if entry and candidate.active then entry.last_active=now end
        if state.pending and candidate.id==state.pending.id and candidate.tool==state.pending.tool then
            pending_candidate=candidate
        end
    end
    if state.pending then
        local capture=state.pending
        local status=probe.status()
        local ready=status.records>0 and status.records==capture.records and now-capture.started>=60
        capture.records=status.records
        if not ready and not (now-capture.started>=CAPTURE_MS or status.dropped>0) then return end
        local room,victim=capture_slot(state,capture.id,now,bridge.swing_replace)
        local ok,err=true,nil
        if room and pending_candidate then
            capture.active=pending_candidate.active
            ok,err=pcall(cache_capture,state,bridge,capture,victim,now)
        else
            probe.stop()
        end
        state.pending=nil
        state.next_capture=now+CAPTURE_GAP_MS
        if not ok then
            probe.stop()
            state.retry[capture.id]=now+RETRY_MS
            state.last_error=tostring(err)
        else state.last_error=nil end
    end
    if df.global.pause_state or now<state.next_capture or state.unavailable then return end
    for _,active in ipairs{true,false} do
        for _,candidate in ipairs(candidates) do
            if (candidate.active==true)==active and capture_slot(state,candidate.id,now,bridge.swing_replace)
                and now>=(state.retry[candidate.id] or 0) then
                local unit=df.unit.find(candidate.id)
                if unit and not matching_atlas(state,unit,candidate.tool) then
                    start_capture(state,candidate,unit,now)
                    return
                end
            end
        end
    end
end
