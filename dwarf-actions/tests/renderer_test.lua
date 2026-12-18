-- A verified AW provider is the only possible source of a renderer.
local root=... or 'dwarf-actions'
local path='/mods/internal/anvilweave/unit-renderer-v1/dwarf-actions-renderer.dll'
local function fixture(opt)
    opt=opt or {}
    local t={loads=0,commands=0,reads=0,enabled=false,flip=true,zlevel=true}
    local n={version=opt.version or '0.8.2',work_snapshot_version=1,lower_steps=true,
        combat_hit_pose=true,combat_attack_variants=true,combat_spear_fx=true,combat_facing=true,
        combat_dodge_passthrough=true,vanilla_work_fx=true,work_flash_fx=not opt.missing_feature}
    function n.install() t.installed=true;return true end
    function n.release_hooks() t.installed=false;return true end
    function n.clear() end
    function n.set_angle(v) return v==0 end
    function n.set_duration(v) return v==100 end
    function n.set_enabled(v) return v and t.installed end
    local api={
        getDFVersion=function() error('client must not classify DF') end,
        getDFHackVersion=function() error('client must not classify DFHack') end,
        getOSType=function() return opt.platform or 'windows' end,
        getTickCount=function() return 0 end,
        findScript=function(name)
            if name=='anvilweave' and opt.missing then return nil end
            return '/mods/'..name..'.lua'
        end,
        run_command_silent=function(cmd,key,value)
            t.commands=t.commands+1
            if cmd=='smooth-movement' then
                assert(key=='flip' or key=='zlevel','Actions must not parse plugin text')
                assert(value=='on' or value=='off')
                t[key]=value=='on'
                return '',0
            end
            assert(key=='smooth-movement' and (cmd=='enable' or cmd=='disable'))
            t.enabled=cmd=='enable'
            if t.enabled then t.flip,t.zlevel=false,false end
            return '',0
        end,
    }
    local env=setmetatable({dfhack=api,df={global={enabler={renderer={_type=opt.backend or 'renderer_2d'}},gps={}}},
        package={loadlib=function(path,name)
            t.loads=t.loads+1
            assert(name=='luaopen_dwarf_actions_renderer' and path==t.expected)
            return function() return n end
        end}},{__index=_G})
    t.expected=path
    local aw={API=1,HOST_API=1,COMPAT_API=1,COMPONENT_API=opt.old and 0 or 1}
    if not opt.no_reader then
        function aw.smoothMovement()
            t.reads=t.reads+1
            if opt.read_error then return nil,'unknown plugin output' end
            if opt.incomplete then return {enabled=false,flip='off'} end
            return {enabled=t.enabled,flip=t.flip,zlevel=t.zlevel}
        end
    end
    function aw.components()
        if opt.failure then error('unreadable') end
        local abi=not opt.no_abi and {actions=opt.abi or '0.8.2'} or nil
        return {['unit-renderer-v1']={state=opt.state or 'verified',abi=abi}}
    end
    function aw.hostProfiles() return {['unit-renderer-v1']={}} end
    function aw.probe(spec)
        if spec.plugins then
            assert(spec.plugins['smooth-movement'])
            return {ok=not opt.no_plugin}
        end
        return {ok=spec.profile~=opt.denied}
    end
    env.io={open=function(file,mode)
        if not opt.no_file and file==path and mode=='rb' then return {close=function() end} end
    end}
    local events=setmetatable({},{__index=env})
    assert(loadfile(root..'/../dwarf-step/scripts/animation-events.lua','t',events))()
    function env.reqscript(name)
        if name=='anvilweave' then return aw end
        assert(name=='internal/dwarf-actions/animation-events')
        return events
    end
    assert(loadfile(root..'/standalone/renderer.lua','t',env))()
    return env,t
end
for _,spec in ipairs{{missing=true},{old=true},{failure=true},{state='absent'},{state='mismatch'},
        {no_abi=true},{abi='0.8.1'},{abi='0.8.3'},{no_reader=true},
        {state='disabled'},{no_plugin=true},{denied='unit-renderer-v1'},{denied='smooth-movement'},
        {no_file=true},{platform='linux'},{backend='renderer_other'}} do
    local renderer,t=fixture(spec)
    assert(not renderer.supported() and not renderer.start(1) and not renderer.path())
    assert(not pcall(renderer.native) and t.loads==0 and t.commands==0)
end
for _,spec in ipairs{{read_error=true},{incomplete=true}} do
    local renderer,t=fixture(spec)
    assert(not renderer.start(1) and t.reads==1 and t.commands==0 and not t.installed)
end
do
    local renderer,t=fixture()
    t.enabled=true
    assert(renderer.start(1))
    renderer.stop()
    assert(t.commands==0 and t.enabled,'must leave a running plugin alone')
end
do
    -- Load the actual private gait and retry a failed restore through AW.
    local opt={read_error=true}
    local renderer,t=fixture(opt)
    local api=renderer.dfhack
    api.getDFPath=function() return '/test' end
    api.filesystem={exists=function()return false end}
    local gait=setmetatable({dfhack=api,require=function()return {cancel=function()end}end},{__index=_G})
    assert(loadfile(root..'/../dwarf-step/scripts/dwarf-walking.lua','t',gait)){
        version='0.8.3',renderer=renderer}
    gait.runtime.prior={enabled=true,flip=false,zlevel=true}
    assert(not gait.shutdown() and gait.runtime.prior and t.reads==1 and t.commands==0)
    opt.read_error=false
    assert(gait.shutdown() and not gait.runtime.prior and t.reads==2)
    assert(t.enabled and not t.flip and t.zlevel)
end
for _,spec in ipairs{{version='0.8.0'},{missing_feature=true}} do
    local renderer,t=fixture(spec)
    assert(not renderer.start(1) and t.commands==0 and not t.installed and t.loads==1)
end
local opt={}
local renderer,t=fixture(opt)
assert(renderer.supported() and renderer.start(1).active)
assert(t.installed and t.enabled and t.loads==1)
local writes=t.commands
opt.incomplete=true
assert(not pcall(renderer.stop) and t.commands==writes and not t.installed and t.enabled)
opt.incomplete=false
renderer.stop()
assert(not t.installed and not t.enabled and t.flip and t.zlevel)
opt.denied='unit-renderer-v1'
local before=t.commands
assert(not renderer.start(2) and not pcall(renderer.native) and t.loads==1 and t.commands==before)
print('PASS: AW renderer profiles, file, plugin and ABI checks, rollback and reactivation')
