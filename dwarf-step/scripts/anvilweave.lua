--@ module = true
-- Standalone Dwarf Walking only. Actions has its own private gait and driver.
local ID, RESOURCE, PRIORITY = 'dwarf_step', 'dwarf.pose', 10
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

function connect(host, version, in_fortress, start_renderer, stop_renderer, load_preferences)
    if not dfhack.findScript('anvilweave') then return nil, 'missing' end
    local aw = reqscript('anvilweave')
    -- Older libraries cannot synchronously detach a native renderer on clear.
    if aw.API~=1 or aw.COOP_API~=1 or aw.CLAIM_API~=1 or type(aw.VERSION)~='string'
            or not aw.VERSION:match('^1%.%d+%.%d+$') then return nil, 'incompatible' end
    aw.register(ID, {version=version, optional={anvilweave='^1.1.1'}})
    if not in_fortress then return nil, 'waiting_for_fortress' end
    local m = aw.tryMod(ID, 1)
    if not m then return nil, 'blocked' end

    local bridge, rt = {}, host.runtime
    local mode, scheduled, requested = 'off', false, false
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
    end

    function bridge.stop(actions)
        -- A blocked waiter may already have lost its map handle and timer.
        if not bridge.report().connected then return end
        if not actions and scheduled then
            scheduled = false
            m:cancel('snapshot')
        end
        if requested then
            m:release(RESOURCE)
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
            local _, _, why = m:claim(RESOURCE, PRIORITY, lost)
            if why then error(why) end
            requested = true
        end
        if not m:owns(RESOURCE) then mode='waiting'; return end
        if not rt.active then assert(start_renderer(true)) end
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
            scheduled, requested, mode=false, false, 'disconnected'
            return {connected=false, state=mode}
        end
        return {connected=true, state=mode, resource=RESOURCE, priority=PRIORITY,
            owner=m:holder(RESOURCE), scheduled=scheduled}
    end

    local function status()
        local p = host.preferences
        return {version=version, active=rt.active, preferred_enabled=p.enabled, state=mode,
            owner=m:holder(RESOURCE), angle=p.angle, duration_ms=p.duration, facing=p.facing,
            lower=p.lower, creatures=p.creatures, generation=rt.generation, changes=rt.changes,
            units=rt.snapshot_units, lower_units=rt.active and rt.snapshot_lower_units or 0}
    end
    local function gait(request)
        local id=type(request)=='table' and request.id
        if not rt.active or math.type(id)~='integer' then return nil end
        local unit=rt.units[id]
        if not unit or unit.visible_gait==nil then return nil end
        return {id=id, style=styles[unit.visible_gait], step=unit.step,
            side=unit.step%2==1 and -1 or 1, generation=rt.generation}
    end
    local ok, why=pcall(function()
        for _, spec in ipairs(options) do control(m,host,table.unpack(spec)) end
        m:provide('status',status)
        m:provide('gait',gait)
    end)
    if not ok then m:clear(); error(why) end
    return bridge
end
