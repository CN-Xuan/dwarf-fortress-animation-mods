--@ module = true
-- Standalone Dwarf Walking only. Actions has its own private gait and driver.
local ID, RESOURCE, PRIORITY = 'dwarf_step', 'dwarf.pose', 10
local SMOOTH='dwarf.smooth_movement'
local MOTION,RENDERER='smooth-movement','unit-renderer-v1'
local function feature(profile)
    return {profile=profile,plugins={[MOTION]={}}}
end
local options = {
    {'enabled', 'Use standalone Walking', 'set_preference'},
    {'facing', 'Face movement direction', 'set_facing'},
    {'creatures', 'Humanoid steps and pet hops', 'set_creatures'},
    {'lower', 'Show lower-floor steps', 'set_lower'},
}
local styles = {[0]='dwarf', [1]='humanoid', [2]='pet'}

local function control(m, host, key, label, setter)
    m:feature(key, label, function() return host.preferences[key] end, function(_, value)
        local ok, why = host[setter](value)
        if not ok then error(why) end
    end)
end

function connect(host, version, in_fortress, start_renderer, stop_renderer, load_preferences, native_abi)
    if not dfhack.findScript('anvilweave') then return nil, 'missing' end
    local aw = reqscript('anvilweave')
    if aw.API~=1 or aw.COOP_API~=1 or aw.CLAIM_API~=1 or aw.HOST_API~=1
            or aw.COMPAT_API~=1 or type(aw.probe)~='function'
            or type(aw.smoothMovement)~='function' then return nil,'incompatible' end
    local profiles=aw.hostProfiles()
    if not profiles[MOTION] then return nil,'incompatible' end
    local features={smooth_movement=feature(MOTION)}
    if profiles[RENDERER] then features.native_gait=feature(RENDERER) end
    -- Keep unreviewed hosts visible to doctor, without probing any DLL.
    aw.register(ID,{version=version,requires={anvilweave='^1.30.0'},
        compatibility={profile=MOTION,features=features}})
    if not aw.check(ID) then return nil,'blocked' end
    if not in_fortress then return nil,'waiting_for_fortress' end
    local m = aw.tryMod(ID, 1)
    if not m then return nil, 'blocked' end
    if not m:canUse('smooth_movement') then return nil,'plugin_unavailable' end
    local bridge, rt = {}, host.runtime
    function bridge.rendererPath()
        if not features.native_gait or aw.COMPONENT_API~=1 or not m:canUse('native_gait') then return end
        -- Profile approval does not describe the user's active graphics mode.
        -- Keep the same guard for self-test, which bypasses normal startup.
        local renderer=df.global.enabler and df.global.enabler.renderer
        if not renderer or not tostring(renderer._type):find('renderer_2d',1,true) then return end
        local component=aw.components()[RENDERER]
        -- A valid older AW component may speak a different snapshot format.
        -- Verify the ABI before loadlib and again on the returned module.
        if component and component.state=='verified' and type(component.abi)=='table'
                and native_abi and component.abi.walking==native_abi then
            return reqscript('internal/dwarf-step/animation-events').renderer_path('walking')
        end
    end
    local basic=not bridge.rendererPath()
    local resource=basic and SMOOTH or RESOURCE
    local group=not basic and aw.CLAIM_MANY_API==1 and {RESOURCE,SMOOTH}
    local feed=not basic and aw.BEHAVIOR_API==1 and reqscript('internal/dwarf-step/animation-events').new(m,aw) or nil
    bridge.basic=basic
    bridge.readMovement=aw.smoothMovement
    function bridge.available()
        local ok,why=m:canUse('smooth_movement')
        if not ok or basic then return ok,why end
        return m:canUse('native_gait')
    end
    rt.motion=feed
    local mode, scheduled, requested = 'off', false, false
    function bridge.retry()
        if feed and mode=='active' and rt.active then feed.start(true,false,false) end
    end
    local function lost(_, _, why)
        -- Called before the next owner is granted control. Never call back
        -- into the arbitration API from here, even when teardown fails.
        if why=='cleared' then
            scheduled, requested, mode = false, false, 'disconnected'
        elseif why=='preempted' then
            mode = 'waiting'
        end
        if rt.active or rt.prior or rt.release_pending then
            local ok, err = stop_renderer()
            if not ok then
                mode = 'error'
                return false, err
            end
        end
        if feed then feed.stop() end
    end

    function bridge.stop(actions)
        if feed then feed.stop() end
        -- A blocked waiter may already have lost its map handle and timer.
        if not bridge.report().connected then return end
        if not actions and scheduled then
            scheduled = false
            m:cancel('snapshot')
        end
        if requested then
            if group then m:releaseMany(group) else m:release(resource) end
            requested = false
        end
        mode = actions and 'actions' or 'off'
    end

    local function update()
        if dfhack.dwarf_actions_owns_walking then
            if mode~='actions' then
                if rt.active then assert(stop_renderer()) end
                bridge.stop(true)
            end
            return
        end
        if mode=='actions' then
            -- The built-in gait may have changed the shared file while it
            -- owned the display. Never write an old copy back on takeover.
            local current = load_preferences()
            host.preferences=current
            if not current.enabled then bridge.stop(false); return end
        end
        if mode=='error' then return end
        if not requested then
            local claim=group and m.claimMany or m.claim
            local _, _, why = claim(m,group or resource,PRIORITY,lost)
            if why then error(why) end
            requested = true
        end
        local owns=group and m.ownsMany or m.owns
        if not owns(m,group or resource) then mode='waiting'; return end
        if not rt.active then
            assert(bridge.available())
            assert(start_renderer(true))
            if feed then feed.start(true,false,false) end
        end
        mode = 'active'
    end

    local function frame()
        if not scheduled or host.runtime~=rt or rt.cooperation~=bridge then return end
        if mode~='active' or dfhack.dwarf_actions_owns_walking then update() end
        if mode~='active' or not rt.active then return end
        local previous = rt.changes
        host.poll()
        if rt.active and rt.changes>previous then
            m:emit('movement', {count=rt.changes-previous, total=rt.changes, generation=rt.generation})
        end
    end

    local function failed(why)
        rt.error=tostring(why)
        local ok = stop_renderer()
        if ok then
            bridge.stop(false)
        elseif scheduled then
            scheduled=false
            m:cancel('snapshot')
        end
        mode='error'
        return false, rt.error
    end
    local function guarded_frame()
        local ok, why=pcall(frame)
        if not ok then
            failed(why)
            error(why)
        end
    end
    function bridge.start()
        if not bridge.report().connected then return false, 'Run dwarf-walking anvilweave to reconnect.' end
        if mode=='error' then
            local ok, why = stop_renderer()
            if not ok then return false, why end
            mode='off'
        end
        if not scheduled then
            local ok, why=pcall(m.every,m,'snapshot',1,'frames',guarded_frame)
            if not ok then return failed(why) end
            scheduled=true
        end
        local ok, why=pcall(update)
        if not ok then return failed(why) end
        return true
    end
    function bridge.report()
        if not pcall(m.enabled, m, 'lower') then
            if feed then feed.stop() end
            scheduled, requested, mode=false, false, 'disconnected'
            return {connected=false, state=mode}
        end
        local r=feed and feed.report() or {behavior='standalone'}
        r.connected,r.state,r.resource,r.priority=true,mode,resource,PRIORITY
        r.renderer_mode=basic and 'smooth_movement' or 'native_gait'
        r.owner,r.scheduled=m:holder(resource),scheduled
        if group then r.resources={group[1],group[2]};r.smooth_owner=m:holder(group[2]) end
        return r
    end

    local function status()
        local p = host.preferences
        return {version=version, active=rt.active, preferred_enabled=p.enabled, state=mode,
            owner=m:holder(resource), renderer_mode=basic and 'smooth_movement' or 'native_gait',
            angle=p.angle, duration_ms=p.duration, facing=p.facing,
            lower=p.lower, creatures=p.creatures, generation=rt.generation, changes=rt.changes,
            units=rt.snapshot_units, lower_units=rt.active and rt.snapshot_lower_units or 0}
    end
    local function gait(request)
        local id=type(request)=='table' and request.id
        if not rt.active or math.type(id)~='integer' then return nil end
        local unit=rt.units[id]
        if not unit or unit.visible_gait==nil then return nil end
        return {id=id, style=styles[unit.visible_gait], step=unit.step,
            side=unit.step%2==1 and -1 or 1, generation=rt.generation,
            moving=unit.moving,direction=unit.direction,move_tick=unit.move_tick,turn_tick=unit.turn_tick}
    end
    local ok, why=pcall(function()
        for _, spec in ipairs(options) do
            if not basic or spec[1]~='creatures' then control(m,host,table.unpack(spec)) end
        end
        m:provide('status',status)
        m:provide('gait',gait)
    end)
    if not ok then m:clear(); error(why) end
    return bridge,nil,basic
end
