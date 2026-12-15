--@ module = true
local renderer = reqscript('internal/dwarf-actions/renderer')
local mode, claimed, legacy, client
local styles = {[0]='dwarf', [1]='humanoid', [2]='pet'}
local gait = setmetatable({}, {__index=_G})
local directory = assert(dfhack.findScript('dwarf-actions')):gsub('\\','/'):match('^(.*)/')
local base = directory..'/internal/dwarf-actions/'
function supported() return renderer.supported() end
function aw_path() return renderer.aw_path and renderer.aw_path() end
function initialize(version)
    if not gait.runtime then
        assert(loadfile(base..'walking.lua','t',gait)){
            version=version, renderer=renderer, path=base..'dwarf-actions-renderer.dll'}
    end
end

-- Claim before loading the legacy command: it can auto-start on import.
local function claim()
    if claimed then return true end
    local ok,reason=supported()
    if not ok then return false,reason end
    dfhack.dwarf_actions_owns_walking = true
    legacy = dfhack.findScript('dwarf-walking') ~= nil
    if legacy then
        local old = reqscript('dwarf-walking')
        if old.runtime and old.runtime.native and
                (old.runtime.active or old.runtime.native.status().hooks_attached) then
            if old.ACTIONS_HANDOFF ~= 1 then
                return false, 'Disable the old Dwarf Walking mod and restart.'
            end
            local ok, why = old.shutdown()
            if not ok then return false, why end
        end
    end
    if gait.reload_preferences then gait.reload_preferences() end
    claimed = true
    return true
end

function current() return mode end
function bind(m,feed)
    assert(not mode, 'Stop the renderer before changing its scheduler')
    client=m
    gait.runtime.motion=feed
end
function get_gait(request)
    local id=type(request)=='table' and request.id
    local rt=gait.runtime
    if mode~='walking' or not rt.active or math.type(id)~='integer' then return nil end
    local u=rt.units[id]
    if not u or u.visible_gait==nil then return nil end
    return {id=id,style=styles[u.visible_gait],step=u.step,side=u.step%2==1 and -1 or 1,
        generation=rt.generation,moving=u.moving,direction=u.direction,move_tick=u.move_tick,turn_tick=u.turn_tick}
end
function status()
    local s=gait.get_status()
    return {legacy_detected=legacy or false,active=s.enabled,angle=s.angle,duration=s.duration_ms,
        facing=s.directional_facing,creatures=s.creatures,lower=s.lower,
        units=s.snapshot_units,changes=s.movement_changes,generation=s.generation,polls=s.polls,
        error=s.error or s.config_error}
end

function configure(option,value)
    if not claimed and gait.reload_preferences then gait.reload_preferences() end
    if option=='duration' or option=='angle' then
        return gait['set_'..option](tonumber(value))
    elseif (option=='facing' or option=='creatures' or option=='lower') and
           (value=='on' or value=='off') then
        return gait['set_'..option](value=='on')
    end
    return false,'Use angle 0..14, duration 100..300, facing on/off, creatures on/off or lower on/off.'
end

local function release()
    -- Map unload may already have invalidated the client and cancelled its timer.
    if client then pcall(client.cancel,client,'snapshot') end
    if gait.runtime.active or gait.runtime.prior or gait.runtime.release_pending then
        local ok, why = gait.shutdown()
        if not ok then return false, why end
    end
    renderer.stop()
    mode = nil
    return true
end

local function activate(tick, walking)
    if walking then
        local ok, why = gait.enable_step(client~=nil)
        if not ok then return nil, why end
        mode = 'walking'
        if client then
            local m,rt=client,gait.runtime
            local generation=rt.generation
            local scheduled,err=pcall(m.every,m,'snapshot',1,'frames',function()
                if mode~='walking' or client~=m or rt.generation~=generation or not rt.active then return end
                local before=rt.changes
                gait.poll()
                if not rt.active then m:cancel('snapshot');return end
                if rt.changes>before then
                    m:emit('movement',{count=rt.changes-before,total=rt.changes,generation=generation})
                end
            end)
            if not scheduled then
                local released, reason=release()
                return nil, released and tostring(err) or reason
            end
        end
        return gait.runtime.native, gait.runtime.generation
    end
    local instance, why = renderer.start(tick,gait.runtime.version)
    if not instance then return nil, why end
    mode = 'vanilla'
    return instance.native
end

function acquire(tick, walking)
    local ok, why = claim()
    if not ok then return nil, why end
    if mode=='walking' and not gait.runtime.active then
        return nil, gait.runtime.error or 'Walking stopped. Use dwarf-actions walk off or restart.'
    end
    if not mode then return activate(tick, walking) end
    if mode=='walking' then return gait.runtime.native,gait.runtime.generation end
    renderer.update(tick)
    return renderer.native()
end

function switch(tick, walking)
    local previous=mode
    local ok,why=claim()
    if not ok then return false,why end
    ok,why=release()
    if not ok then return false,why end
    local instance,err=activate(tick,walking)
    if not instance then
        if previous then activate(tick,previous=='walking') end
        return false,err
    end
    return true
end

function stop()
    local ok,why=release()
    if not ok then error(why) end
    claimed,legacy=nil,nil
    dfhack.dwarf_actions_owns_walking=nil
end
