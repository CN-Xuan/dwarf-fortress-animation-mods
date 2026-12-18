--@ module = true
-- One owner for Actions' WALK and DF renderers. Loading this adapter does
-- not load the DLL, claim the display, or write settings.
local ID, SLOT, PRIORITY='dwarf_actions_playtest','dwarf.pose',20
local features={
    {'enabled','Enable Dwarf Actions'},
    {'walk','Use built-in walking'},
    {'work','Show work animations'},
    {'combat','Show combat animations'},
    {'talk','Lean when speaking (DwarfTalk)'},
}

local function feature(m,rt,change,key,label)
    m:feature(key,label,function()
        if key=='enabled' then return rt.enabled end
        return rt.settings[key]
    end,function(_,value) assert(change(key,value)) end)
end

function connect(host,version,walk,in_fortress)
    if not dfhack.findScript('anvilweave') then return nil,'missing' end
    local aw=reqscript('anvilweave')
    if aw.API~=1 or aw.COOP_API~=1 or aw.CLAIM_API~=1 or type(aw.VERSION)~='string'
        or not aw.VERSION:match('^1%.%d+%.%d+$') then return nil,'incompatible' end
    local checks=aw.COMPAT_API==1 and aw.HOST_API==1 and aw.COMPONENT_API==1
        and aw.hostProfiles()['unit-renderer-v1']~=nil
    aw.register(ID,{version=version,optional={anvilweave='^1.1.1'},
        compatibility=checks and {features={native_renderer={
            profile='unit-renderer-v1',plugins={['smooth-movement']={}}}}} or nil})
    if not in_fortress then return nil,'waiting_for_fortress' end
    local m,why=aw.tryMod(ID,1)
    if not m then return nil,'blocked',why end
    if not checks then return nil,'speed_only','AnvilWeave renderer verification unavailable' end
    local ready,reason=m:canUse('native_renderer')
    if not ready then return nil,'speed_only',reason end
    local rt=host.runtime
    if rt.host_error then return nil,'speed_only',rt.host_error end
    local bridge={}
    local group=aw.CLAIM_MANY_API==1 and {SLOT,'dwarf.smooth_movement'}
    local feed=aw.BEHAVIOR_API==1 and reqscript('internal/dwarf-actions/animation-events').new(m,aw) or nil
    bridge.motion=feed
    local state='idle'
    local function sync()
        if not feed then return end
        if state~='held' then feed.stop();return end
        local s=rt.settings
        feed.start(s.walk,s.work,s.work or s.talk)
    end
    bridge.retry=sync
    local function connected()
        -- A waiter can be cleared without losing ownership. Probe two
        -- controls since one may be busy running its setter.
        if state~='disconnected' and not pcall(m.enabled,m,'work')
            and not pcall(m.enabled,m,'enabled') then state='disconnected';sync() end
        return state~='disconnected'
    end
    local function lost(_,_,reason)
        -- A thrown teardown error vetoes preemption. Do not release or
        -- request a claim from within AnvilWeave's synchronous callback.
        if state=='held' then host.stop_renderer() end
        if feed then feed.stop() end
        if reason=='cleared' then state='disconnected'
        elseif reason=='preempted' then state='waiting'
        else state='idle' end
    end
    function bridge.acquire()
        if state=='held' then return true end
        if state=='disconnected' then return false end
        if state=='waiting' then
            local ok,owns=pcall(group and m.ownsMany or m.owns,m,group or SLOT)
            if not ok then state='disconnected';return false end
            if not owns then return false end
        else
            if not connected() then return false end
            local claim=group and m.claimMany or m.claim
            local held,_,why=claim(m,group or SLOT,PRIORITY,lost)
            if why then error(why) end
            if not held then state='waiting';return false end
        end
        state='held'
        sync()
        return true
    end
    function bridge.release()
        if state~='held' and state~='waiting' then return end
        -- The host has already stopped the renderer. An ordinary release
        -- can synchronously promote the next waiting renderer.
        state='idle'
        sync()
        if not pcall(group and m.releaseMany or m.release,m,group or SLOT) then state='disconnected' end
    end
    function bridge.report()
        local ok=connected()
        local r=feed and feed.report() or {behavior='standalone'}
        r.connected,r.state,r.resource,r.priority=ok,state,SLOT,PRIORITY
        if ok then
            r.owner=m:holder(SLOT)
            if group then r.resources={group[1],group[2]};r.smooth_owner=m:holder(group[2]) end
        end
        return r
    end
    function bridge.changed(key,value)
        if connected() then
            if key=='walk' or key=='work' or key=='talk' then sync() end
            m:emit('animation.changed',{key=key,enabled=value})
        end
    end
    local function status()
        local s=rt.settings
        return {version=version,enabled=rt.enabled,walk=s.walk,work=s.work,combat=s.combat,
            talk=s.talk,mode=walk.current() or 'off',state=state,owner=m:holder(SLOT),
            walking=walk.status().active,publishes=rt.publishes or 0,
            gestures=rt.gestures or 0}
    end
    local ok,err=pcall(function()
        for _,entry in ipairs(features) do
            feature(m,rt,host.change_setting,table.unpack(entry))
        end
        m:provide('status',status)
        m:provide('gait',walk.get_gait)
        m:listen('dwarf_talk','dialogue.delivered','speaker',function(event)
            if state=='held' and rt.settings.talk and type(event)=='table'
                and event.kind~='mutter' and math.type(event.speaker_id)=='integer'
                and event.speaker_id>=0 and event.speaker_id<=2147483647 then
                host.speaker_gesture(event.speaker_id)
            end
        end)
        walk.bind(m,feed)
    end)
    if not ok then m:clear();error(err) end
    return bridge
end
