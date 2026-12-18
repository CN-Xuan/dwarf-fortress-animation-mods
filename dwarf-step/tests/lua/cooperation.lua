-- Reuse the standalone DFHack sandbox. This small provider models one
-- resource, a higher-priority rival, and the public AnvilWeave client API.
local sandbox,case,check,CONFIG,script,version=...
local ID,POSE,RIVAL='dwarf_step','dwarf.pose','scene'
local bridge_path=DWARF_WALKING_TEST_ROOT..'/scripts/anvilweave.lua'

local function setup(kind)
    local model=sandbox{skip_load=true,occupancy_snapshot=true}
    local env=model.env
    local c={id=ID,events={},features={},services={},claims=0,timers=0}
    local aw={API=1,COOP_API=1,CLAIM_API=1,VERSION='1.30.0',HOST_API=1,COMPAT_API=1,COMPONENT_API=1}
    function aw.hostProfiles() return {['smooth-movement']={},['unit-renderer-v1']={}} end
    function aw.components() return {['unit-renderer-v1']={state='verified',abi={walking='0.2.15'}}} end
    function aw.probe() return {ok=true} end
    function aw.smoothMovement()
        return {enabled=model.base.enabled,flip=model.base.flip,zlevel=model.base.zlevel}
    end
    function aw.check() return true end
    function c:canUse(key) return key=='native_gait' or key=='smooth_movement' end
    if kind=='legacy' then aw.VERSION='1.0.0';aw.COOP_API=nil;aw.CLAIM_API=nil end
    if kind=='no_loss' then aw.VERSION='1.1.0';aw.CLAIM_API=nil end
    function aw.register(id,spec)
        assert(id==ID and spec.version==version and spec.requires.anvilweave)
        assert(spec.compatibility.profile=='smooth-movement' and not spec.compatibility.df and not spec.compatibility.dfhack)
        assert(spec.compatibility.features.native_gait.profile=='unit-renderer-v1')
        c.registered=true
    end
    function aw.tryMod(id,api)
        assert(id==ID and api==1 and c.registered and model.map)
        if kind=='blocked' then return nil,'blocked' end
        return c
    end
    local function owner() return c.rival and RIVAL or c.lost and ID or nil end
    local function notify(next_owner,why)
        assert(not c.busy and owner()==ID)
        c.busy=true
        local ok,result,reason=pcall(c.lost,POSE,next_owner,why)
        c.busy=false
        assert(ok,result)
        return result~=false,reason
    end
    function c:claim(resource,priority,lost)
        assert(not c.busy and resource==POSE and priority==10 and type(lost)=='function')
        c.claims,c.lost=c.claims+1,lost
        return owner()==ID,owner()
    end
    function c:holder(resource) assert(resource==POSE);return owner() end
    function c:owns(resource) return self:holder(resource)==ID end
    function c:release(resource)
        assert(not c.busy and resource==POSE)
        if not c.lost then return false end
        if owner()==ID then notify(nil,'released') end
        c.lost=nil
        return true
    end
    function c:preempt()
        if owner()==ID then
            local ok,why=notify(RIVAL,'preempted')
            if not ok then return false,why end
            assert(not model.enabled,'native renderer must be detached before changing owner')
        end
        c.rival=true
        return true
    end
    function c:every(key,n,unit,fn)
        assert(key=='snapshot' and n==1 and unit=='frames')
        c.timer,c.timers=fn,c.timers+1
    end
    function c:cancel(key) assert(key=='snapshot');c.timer=nil end
    function c:feature(key,label,read,write)
        assert(#label>0)
        c.features[key]={read=read,write=write}
    end
    function c:enabled(key) return assert(c.features[key]).read(c) end
    function c:setEnabled(key,value)
        if c:enabled(key)~=value then c.features[key].write(c,value) end
        assert(c:enabled(key)==value)
    end
    function c:provide(key,fn) c.services[key]=fn end
    function c:emit(topic,payload)
        assert(topic=='movement')
        c.events[#c.events+1]=payload
        return 1,0
    end
    function c:clear()
        assert(not c.busy)
        if owner()==ID then notify(nil,'cleared') end
        c.lost,c.timer,c.features,c.services=nil,nil,{},{}
    end
    local find=env.dfhack.findScript
    env.dfhack.findScript=function(name)
        if name=='anvilweave' and kind~='missing' then return 'mods/anvilweave.lua' end
        return find(name)
    end
    local bridge=setmetatable({},{__index=env})
    env.reqscript=function(name)
        if name=='internal/dwarf-step/anvilweave' then return bridge end
        if name=='internal/dwarf-step/animation-events' then
            return {renderer_path=function() return 'mods/internal/anvilweave/unit-renderer-v1/dwarf-step-native.dll' end}
        end
        assert(name=='anvilweave' and kind~='missing')
        if kind=='broken' then error('broken install') end
        return aw
    end
    assert(loadfile(bridge_path,'t',bridge))()
    function c:load()
        model.map=true
        env.dfhack.onStateChange.dwarf_step(env.SC_MAP_LOADED)
    end
    function c:command(...)
        env.dfhack_flags.module=false
        assert(loadfile(script,'t',env))(...)
        env.dfhack_flags.module=true
    end
    model.reload()
    return model,env,c
end

case('Walking keeps settings and renderer untouched without a compatible AW bridge',function()
    for kind,reason in pairs{missing='missing',legacy='incompatible',no_loss='incompatible',
            broken='unavailable'} do
        local m,e,c=setup(kind)
        c:load()
        local info=e.get_status().anvilweave
        check(not info.connected and info.state==reason,kind..' reports the fallback reason')
        check(not e.enable_step() and not m.enabled and not next(m.scheduled) and not c.timer,kind..' stays idle')
        check(m.loads==0 and not next(m.commands),kind..' no native or plugin startup')
        check(not pcall(c.command,c,'self-test') and m.loads==0,kind..' rejects manual DLL load')
        check(not c.lost and not next(c.features) and not next(c.services),kind..' has no stale API')
        assert(e.shutdown())
        check(not m.enabled and not next(m.scheduled),kind..' shuts down normally')
    end
end)

case('a registry conflict cannot bypass arbitration via local frames',function()
    local m,e,c=setup('blocked')
    c:load()
    check(e.get_status().anvilweave.state=='blocked' and not e.enable_step(),'explicit block respected')
    check(m.loads==0 and not m.enabled and not next(m.scheduled) and not c.timer,'no renderer or timer')
end)

case('higher-priority renderer at startup and synchronous handoff',function()
    local m,e,c=setup()
    check(not c.timer and m.loads==0 and not c.lost,'no title activity')
    c:preempt()
    c:load()
    local report=e.get_status().anvilweave
    check(report.state=='waiting' and report.owner==RIVAL and report.scheduled,'waiting on load')
    c.timer()
    check(m.loads==0 and #m.commands==0 and c.claims==1,'waiter never touches smooth movement')
    c.rival=false
    c.timer()
    check(m.enabled and c:owns(POSE) and not next(m.scheduled),'one managed frame driver')
    local polls=e.runtime.polls
    check(c:preempt() and not m.enabled and not m.base.enabled,'immediate teardown and restoration')
    check(c.services.status().state=='waiting' and not c.services.gait{id=42},'no stale gait')
    c.timer()
    check(e.runtime.polls==polls and m.installs==1 and c.claims==1,'no polling or reclaim while waiting')
    c.rival=false
    c.timer()
    check(m.enabled and e.runtime.polls==polls+1 and c.timers==1,'resumes on the original timer')
    local native=e.runtime.native
    native.release_hooks=function()return false,'busy renderer' end
    local ok,why=c:preempt()
    check(not ok and why and c:owns(POSE) and e.runtime.release_pending,'failed teardown vetoes handoff')
    local installs=m.installs
    if c.timer then c.timer() end
    check(m.installs==installs,'failed release never starts another renderer')
    native.release_hooks=nil
    check(e.shutdown() and not m.enabled and not c.lost,'explicit stop can retry native teardown')
end)

case('Walking services and batched movement notifications',function()
    local m,e,c=setup()
    e.df.global.gps.main_viewport={dim_x=30,dim_y=30}
    e.df.global.world.raws.creatures.all[2]={creature_id='CAT'}
    local u=m.citizens[1]
    local cat={id=51,race=2,pos={x=12,y=18,z=3},flags1={}}
    m.citizens[2]=cat
    c:load()
    c.timer()
    local status=c.services.status()
    check(status.active and status.owner==ID and status.state=='active' and status.version==version,'live status')
    check(status.units==2 and status.duration_ms==200 and status.angle==10 and status.changes==0,'snapshot metrics')
    check(not status.config_path and not status.native_path and not status.base_prior,'service omits internals')
    check(not c.services.gait() and not c.services.gait{id='42'} and not c.services.gait{id=444},'invalid gait requests')
    check(c.services.gait{id=42}.style=='dwarf' and c.services.gait{id=51}.style=='pet','eligible styles')
    check(#c.events==0,'no stationary event')
    u.pos.x,cat.pos.y=11,19
    c.timer()
    local gait=c.services.gait{id=42}
    check(gait.id==42 and gait.step==1 and gait.side==-1,'step snapshot')
    gait.step=99
    check(c.services.gait{id=42}.step==1 and c.events[1].generation==gait.generation,'detached snapshot')
    check(#c.events==1 and c.events[1].count==2 and c.events[1].total==2,'one batch for two adjacent moves')
    u.pos.x=12
    c.timer()
    check(c.services.gait{id=42}.side==1 and c.events[2].count==1 and c.events[2].total==3,'next frame')
    u.flags1.on_ground=true
    c.timer()
    check(not c.services.gait{id=42} and #c.events==2,'no gait for prone citizen')
    u.flags1.on_ground=false
    u.pos.x=100
    c.timer()
    check(not c.services.gait{id=42} and #c.events==2,'teleport and offscreen unit')
end)

case('Walking feature persistence and rollback',function()
    local m,e,c=setup()
    c:load()
    for _,key in ipairs{'enabled','facing','creatures','lower'} do
        check(c:enabled(key),'default '..key)
        m.fail_write=true
        check(not pcall(c.setEnabled,c,key,false) and c:enabled(key),'write failure restores '..key)
        check(m.base.flip and m.enabled and c:owns(POSE),'native state restored for '..key)
        m.fail_write=false
        c:setEnabled(key,false)
        check(m.files[CONFIG][key]==false,'saved '..key)
        if key=='enabled' then
            check(not m.enabled and not c.timer and not c.lost and not c.services.status().active,'full stop')
        end
        c:setEnabled(key,true)
        check(m.files[CONFIG][key] and m.enabled and c.timer,'re-enabled '..key)
    end
    m.fail_rename=true
    check(not pcall(c.setEnabled,c,'facing',false) and m.base.flip and e.preferences.facing and
        m.files[CONFIG].facing,'replacement failure restores file and renderer')
end)

case('Walking clear, reconnect and stale callbacks across unload',function()
    for _,active in ipairs{true,false} do
        local m,e,c=setup()
        if not active then c:preempt() end
        c:load()
        local stale=c.timer
        c:clear()
        check(not m.enabled and not c.timer and not c.lost and not next(c.services),'cleared state')
        check(not e.get_status().anvilweave.connected,'disconnected status')
        c.rival=false
        c:command('anvilweave')
        c:command('anvilweave')
        check(m.enabled and c:owns(POSE) and c.timers==2 and not next(m.scheduled),'idempotent reconnect')
        local polls=e.runtime.polls
        stale()
        check(e.runtime.polls==polls,'old callback cannot sample after reconnect')
        stale=c.timer
        m.map=false
        if active then c:clear() end
        e.dfhack.onStateChange.dwarf_step(e.SC_MAP_UNLOADED)
        if not active then c:clear() end
        check(not m.enabled and not c.timer and not c.lost and not m.base.enabled,'either unload order')
        c:load()
        stale()
        check(m.enabled and c.timer~=stale and e.runtime.polls==polls,'next map rejects stale frames')
    end
end)

case('Walking native failures and external disable do not retry each frame',function()
    for _,issue in ipairs{'install','snapshot','external'} do
        local m,e,c=setup()
        m.fail_install=issue=='install'
        c:load()
        local stale=c.timer
        if issue~='install' then
            if issue=='snapshot' then m.fail_snapshot=true else m.base.enabled=false end
            m.clock=m.clock+500
            stale()
        end
        check(not m.enabled and not c.timer and not c.lost and not next(m.scheduled),'stopped after '..issue)
        check(not m.base.enabled and e.runtime.error and c:enabled('enabled'),'preserve preference on '..issue)
        local installs=m.installs
        m.fail_install,m.fail_snapshot=false,false
        if stale then stale() end
        m.reload()
        check(m.installs==installs and not m.enabled,'stays stopped after '..issue)
        check(e.set_preference(true) and m.enabled and c.timer,'manual recovery after '..issue)
    end
end)

case('Actions takes precedence at startup and during takeover',function()
    for _,startup in ipairs{true,false} do
        local m,e,c=setup()
        e.dfhack.dwarf_actions_owns_walking=startup
        c:load()
        if not startup then
            check(m.enabled and c:owns(POSE),'standalone active before Actions takeover')
            e.dfhack.dwarf_actions_owns_walking=true
            assert(e.shutdown())
        end
        c.timer()
        check(not m.enabled and not c.lost and c.services.status().state=='actions','no duplicate renderer')
        check(not pcall(c.setEnabled,c,'facing',false) and m.writes==0,'Actions owns shared preferences')
        m.files[CONFIG]={schema=1,enabled=true,angle=7,duration=230,facing=false}
        e.dfhack.dwarf_actions_owns_walking=nil
        c.timer()
        check(m.enabled and c:owns(POSE) and m.angle==7 and m.duration==230 and not m.base.flip,'fresh settings')
        check(c:enabled('lower') and c:enabled('creatures') and m.writes==0,'defaults do not overwrite the file')
        e.dfhack.dwarf_actions_owns_walking=true
        c.timer()
        check(not m.enabled and not c.lost,'frame-only takeover also stops standalone')
        m.files[CONFIG].enabled=false
        e.dfhack.dwarf_actions_owns_walking=nil
        c.timer()
        check(not m.enabled and not c.timer and not c:enabled('enabled'),'honors opt-out on return')
    end
end)
