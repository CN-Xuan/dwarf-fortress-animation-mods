-- Run inside the isolated QA DFHack, never against its live game structures.
local script_path, output_path, library_path, sampler_path, archive = ...
archive = archive or DWARF_WALKING_TEST_ROOT..'/native/archive'
assert(script_path and output_path, 'Expected source script and result paths')
local real_json = require('json')
local checks, cases = 0, {}
local benchmarks={}
local function check(condition, label)
    checks=checks+1
    assert(condition, label)
end
local function clone(value)
    if type(value) ~= 'table' then return value end
    local out={};for k,v in pairs(value) do out[k]=clone(v) end;return out
end
local CONFIG='C:/qa/dfhack-config/dwarf-step.json'
local function sandbox(options)
    options=options or {}
    local fs=options.fs or {}
    local model={map=false,fortress=true,clock=0,base={enabled=false,flip=false,zlevel=false},
        files=fs,commands={},scheduled={},rows='',writes=0,loads=0,enabled=false,angle=10,duration=200,
        citizens={{id=42,race=0,pos={x=10,y=20,z=3},flags1={on_ground=false,caged=false}}}}
    local source_file=assert(io.open(options.script_path or script_path,'rb'))
    local source_text=source_file:read('*a');source_file:close()
    -- Model the standalone native build, even when the same Lua source is
    -- also embedded in Actions. The historical fixtures used a literal.
    local expected_version=assert(source_text:match("local VERSION = host and host%.version or '([^']+)'")
        or source_text:match("local VERSION = '([^']+)'"), 'Missing standalone Walking version')
    if source_text:find('local NATIVE_ABI',1,true) then expected_version='0.2.15' end
    -- Archived comparison scripts use the game and DFHack versions they shipped with.
    local archived=source_text:find('53.16-r3',1,true)~=nil
    local fixture_df=archived and 'v0.53.16 win64 STEAM' or 'v0.53.17 win64 STEAM'
    local fixture_hack=archived and '53.16-r3' or '53.17-r1'
    model.expected_flip=source_text:find('local DIRECTIONAL_FACING = true',1,true)~=nil or source_text:find('facing=true',1,true)~=nil
    local native={}
    function native.status() return {version=expected_version,viewport_guard=true,viewport_live_binding=true,viewport_continuity=true,empty_frame_guard=true,late_empty_frame_guard=true,complete_frame_reuse=true,terrain_pan_sync=true,stationary_frame_history=not model.no_history,expanded_redraw_guard=not model.no_redraw,animation_timing=true,healthy=not model.unhealthy,
        restart_required=model.unhealthy or false,active=model.enabled,enabled=model.enabled,
        error=model.unhealthy and 'foreign SDL slot' or '',binding_ready=model.base.enabled} end
    function native.install() model.installs=(model.installs or 0)+1;if model.fail_install then return false,'injected install failure' end;return true end
    function native.set_enabled(v)
        if v and model.fail_activate then return false,'injected activation failure' end
        model.enabled=v;return true
    end
    function native.set_angle(v) model.angle=v;return true end
    function native.set_duration(v) if model.fail_duration then return false,'injected timing failure' end;model.duration=v;return true end
    function native.set_far(v) model.far=v;return true end
    if not options.legacy_foot_api then
        function native.set_foot_status_tiles(...)
            if model.fail_foot then return false,'injected status texture failure' end
            model.foot_tiles={...};return true
        end
        function native.set_head_status_tiles(...) model.head_tiles={...};return true end
    end
    function native.snapshot(text,viewport,slot,actors,x,y,z,...)
        assert(viewport==4096 and slot==8192,'main viewport identity and live slot required')
        if model.fail_snapshot then return false,'injected snapshot failure' end
        model.rows=text;model.actors=actors;model.ramp_view=z and {x,y,z};model.lower_rows={...}
        return true
    end
    native.occupancy_snapshot=options.occupancy_snapshot
    native.lower_steps=options.lower_steps
    function native.clear() model.rows='';return true end
    local fake_json={}
    function fake_json.decode_file(path)
        if fs[path]=='broken' then error('broken json') end
        assert(fs[path]~=nil,'missing file');return clone(fs[path])
    end
    function fake_json.encode_file(data,path)
        if model.fail_write then error('injected write failure') end
        fs[path]=clone(data);model.writes=model.writes+1
    end
    fake_json.encode=real_json.encode
    local repeat_util={}
    function repeat_util.cancel(name) model.scheduled[name]=nil end
    function repeat_util.scheduleEvery(name,_,_,callback) model.scheduled[name]=callback;callback() end
    local env=setmetatable({}, {__index=_G})
    env.runtime=nil;env.preferences=nil
    env.SC_MAP_LOADED=101;env.SC_MAP_UNLOADED=102;env.SC_WORLD_UNLOADED=103
    env.dfhack_flags={module=true}
    env.print=function()end
    env.require=function(name) if name=='repeat-util' then return repeat_util elseif name=='json' then return fake_json end;error('unexpected require '..name)end
    env.package={loadlib=function(path,symbol)
        model.loads=model.loads+1;model.dll_path=path
        assert(symbol=='luaopen_dwarf_step_native');return function()return native end
    end}
    env.os={remove=function(path)fs[path]=nil;return true end,
        rename=function(a,b)
            if model.fail_rename and b==CONFIG then model.fail_rename=false;return nil,'injected rename failure' end
            if fs[a]==nil or fs[b]~=nil then return nil,'rename collision' end
            fs[b]=fs[a];fs[a]=nil;return true
        end}
    env.df={tiletype_shape={EMPTY=0,FLOOR=1,RAMP=2,RAMP_TOP=3,STAIR_UP=4,STAIR_DOWN=5,STAIR_UPDOWN=6},sizeof=function(obj)return 128,obj=='main_slot' and 8192 or 4096 end,global={gps={main_viewport={},_field=function()return 'main_slot'end},window_x=0,window_y=0,window_z=3,enabler={renderer={_type='renderer_2d'}},
        world={raws={creatures={all={[0]={creature_id='DWARF'},[1]={creature_id='HUMAN'}}}}}}}
    env.dfhack={onStateChange={},getDFPath=function()return 'C:/qa'end,
        maps={getTileType=function()return nil end},
        getOSType=function()return model.platform or 'windows'end,
        getDFVersion=function()return model.df_version or fixture_df end,
        getDFHackVersion=function()return model.hack_version or fixture_hack end,
        isMapLoaded=function()return model.map end,world={isFortressMode=function()return model.fortress end},
        filesystem={exists=function(path)return fs[path]~=nil end},
        findScript=function(name)
            if name=='dwarf-walking' then return 'C:/qa/mods/dwarf-step/scripts_modinstalled/dwarf-walking.lua' end
        end,
        getTickCount=function()model.clock=model.clock+1;return model.clock end,
        printerr=function(text)model.message=text end,
        screen={findGraphicsTile=function(page,x,y)
            assert(page=='UNIT_STATUS' and x==0 and y>=0 and y<=40)
            if model.missing_tiles then return nil end
            if model.bad_tiles then error('graphics unavailable') end
            local base=model.tile_base or 1000
            return base+y,base+y+100
        end},
        units={getCitizens=function()return model.citizens end,isActive=function(u)
                u.flags2=u.flags2 or {};u.caste=u.caste or 0
                return u.active~=false
            end,
            isCitizen=function(u)
                if model.membership_source~=model.citizens or model.membership_count~=#model.citizens then
                    model.membership_source=model.citizens;model.membership_count=#model.citizens;model.members={}
                    for _,citizen in ipairs(model.citizens)do model.members[citizen]=true end
                end
                return model.members[u] and not u.resident or false
            end,isResident=function(u)return u.resident or false end},
        run_command_silent=function(...)
            local args={...};local text=table.concat(args,' ');model.commands[#model.commands+1]=text
            if model.fail_command==text then model.fail_command=nil;return 'injected command failure',1 end
            if text=='smooth-movement' then
                return ('smooth-movement: %s\nsprite flipping: %s\nlower z-level animation: %s\n'):format(
                    model.base.enabled and 'enabled' or 'disabled',model.base.flip and 'on' or 'off',model.base.zlevel and 'on' or 'off'),0
            elseif args[1]=='enable' then model.base.enabled=true;model.base.flip=false;model.base.zlevel=false
            elseif args[1]=='disable' then model.base.enabled=false;model.base.flip=false;model.base.zlevel=false
            elseif args[2]=='flip' then model.base.flip=args[3]=='on'
            elseif args[2]=='zlevel' then model.base.zlevel=args[3]=='on'
            else error('unexpected command '..text)end
            return '',0
        end}
    env.qerror=error
    -- Keep the animation and persistence cases independent of the registry.
    -- The cooperation and compatibility suites replace this stub with the
    -- real bridge and test policy decisions independently.
    if not options.script_path and not options.no_aw then
        model.bridge={connect=function(_,_,_,start)
            return {
                available=function() return not model.deny,'AW denied the renderer' end,
                readMovement=function()
                    if model.unreadable then return nil,'Movement status unavailable' end
                    return clone(model.base)
                end,
                rendererPath=function() return 'C:/qa/AW/unit-renderer-v1/dwarf-step-native.dll' end,
                report=function() return {connected=true} end,
                start=function() return start(false) end,
                stop=function() end,
            }
        end}
        env.reqscript=function(name)
            assert(name=='internal/dwarf-step/anvilweave')
            return model.bridge
        end
    end
    env.df.global.world.units=setmetatable({}, {__index=function(_,key)if key=='active'then return model.citizens end end})
    model.reload=function()
        assert(loadfile(options.script_path or script_path,'t',env))()
        if sampler_path and not options.script_path then
            env.update_snapshot=assert(loadfile(sampler_path))()(env.runtime,env.df,env.dfhack)
        end
    end
    if not options.skip_load then model.reload() end
    model.env=env;return model
end

local function case(name,fn)
    local before=checks;fn();cases[#cases+1]={name=name,checks=checks-before}
end

case('unreadable AW movement state leaves plugin settings untouched',function()
    local m=sandbox()
    m.map=true
    m.unreadable=true
    m.base.enabled=true
    m.base.flip=true
    check(not m.env.enable_step(),'require a complete movement snapshot')
    check(m.base.enabled and m.base.flip and #m.commands==0,'no direct status parsing or writes')
end)

case('foot status graphics are resolved on activation and reload',function()
    local m=sandbox();m.map=true;check(m.env.enable_step(),'start status follow')
    check(#m.foot_tiles==8 and m.foot_tiles[1]==1037 and m.foot_tiles[2]==1137,'official color and gray IDs')
    check(#m.head_tiles==74 and m.head_tiles[1]==1000,'head status IDs include nonwalking actors')
    m.env.set_preference(false);m.tile_base=2000
    check(m.env.set_preference(true),'restart after graphics reload')
    check(m.foot_tiles[1]==2037,'new graphics IDs replace previous IDs')
    m.env.set_preference(false);m.missing_tiles=true
    check(m.env.set_preference(true) and #m.foot_tiles==0,'missing lookup clears old whitelist')
    m.env.set_preference(false);m.bad_tiles=true;m.missing_tiles=false
    check(m.env.set_preference(true) and #m.foot_tiles==0,'lookup errors remain conservative')
    m.env.set_preference(false);m.fail_foot=true
    check(not m.env.set_preference(true) and not m.enabled,'native failure rolls back activation')
    local legacy=sandbox{legacy_foot_api=true};legacy.map=true
    check(legacy.env.enable_step(),'legacy native API remains supported')
end)

case('default title discovery is inert',function()
    local m=sandbox();check(not m.enabled and m.loads==0,'title must not load native')
    check(m.env.preferences.enabled and m.env.preferences.angle==10 and m.env.preferences.duration==200,'defaults')
end)
case('restore all eight prior base states on map and world unload',function()
    for _,enabled in ipairs{false,true} do for _,flip in ipairs{false,true} do for _,zlevel in ipairs{false,true} do
        local m=sandbox();m.map=true;m.base={enabled=enabled,flip=flip,zlevel=zlevel}
        check(m.env.enable_step(),'start');check(m.base.enabled and m.base.flip==m.expected_flip and not m.base.zlevel,'temporary base config')
        m.map=false;m.env.dfhack.onStateChange.dwarf_step(102);m.env.dfhack.onStateChange.dwarf_step(103)
        check(m.base.enabled==enabled and m.base.flip==flip and m.base.zlevel==zlevel,'complete prior state restored')
        check(not m.enabled and not m.env.runtime.prior and next(m.scheduled)==nil,'all runtime stopped')
        check(m.env.preferences.enabled,'unloading must retain enable preference')
    end end end
end)
case('activation failures roll back upstream options',function()
    for _,failure in ipairs{'fail_install','fail_activate','fail_snapshot','fail_duration'} do
        local m=sandbox();m.map=true;m.base={enabled=true,flip=true,zlevel=true};m[failure]=true
        local ok=m.env.enable_step();check(not ok,failure..' rejected')
        check(m.base.enabled and m.base.flip and m.base.zlevel,'failed start restores settings')
        check(not m.enabled and not m.env.runtime.active and next(m.scheduled)==nil,'failed start leaves no active callback')
    end
end)
case('world unload retries a failed map cleanup without a live claim',function()
    local m=sandbox()
    m.map=true
    m.base={enabled=false,flip=true,zlevel=true}
    check(m.env.enable_step(),'start before unloading')
    m.map=false
    m.unreadable=true
    local writes=#m.commands
    m.env.dfhack.onStateChange.dwarf_step(102)
    local rt=m.env.runtime
    check(not rt.cooperation and rt.prior and rt.prior_reader and rt.restore_error,'reader kept for retry')
    check(#m.commands==writes,'unknown state was not overwritten')
    m.unreadable=false
    m.env.dfhack.onStateChange.dwarf_step(103)
    check(not m.base.enabled and m.base.flip and m.base.zlevel,'original options restored')
    check(not rt.prior and not rt.prior_reader and not rt.restore_error,'cleanup complete')
end)
case('failed restoration retains the original state for retry',function()
    local m=sandbox();m.map=true;m.base={enabled=true,flip=true,zlevel=true};check(m.env.enable_step(),'start')
    m.fail_command='smooth-movement flip on';check(not m.env.shutdown(),'restore reports failure')
    check(m.env.runtime.prior and m.env.runtime.prior.flip,'snapshot retained')
    check(m.env.shutdown(),'restore retry succeeds');check(m.base.flip and m.base.zlevel,'retry restores both options')
end)
case('preferences survive process-style reload',function()
    local m=sandbox();check(m.env.set_angle(7.5),'save angle');check(m.env.set_duration(240),'save duration');check(m.env.set_preference(false),'save disabled')
    local second=sandbox{fs=m.files};second.map=true;second.env.dfhack.onStateChange.dwarf_step(101)
    check(not second.enabled and not second.env.preferences.enabled,'off persists after restart and map load')
    check(second.env.preferences.angle==7.5,'angle persists')
    check(second.env.preferences.duration==240,'duration persists')
    check(second.env.set_preference(true),'enable preferred');check(second.enabled and second.angle==7.5 and second.duration==240,'saved settings applied')
end)
case('broken settings disable autostart and explicit command repairs',function()
    local m=sandbox{fs={[CONFIG]='broken'}};m.map=true;m.env.dfhack.onStateChange.dwarf_step(101)
    check(not m.enabled and m.env.runtime.config_error,'bad settings are visible and inert')
    check(m.env.set_preference(true),'repair settings');check(not m.env.runtime.config_error,'configuration error cleared')
end)
case('interrupted preference replacement recovers the complete backup',function()
    local m=sandbox{fs={[CONFIG..'.previous']={schema=1,enabled=false,angle=6}}}
    m.map=true;m.env.dfhack.onStateChange.dwarf_step(101)
    check(not m.env.preferences.enabled and not m.enabled,'recovered disabled preference stays off')
    check(m.env.preferences.angle==6,'recovered angle retained')
    check(m.env.set_angle(9) and m.files[CONFIG].angle==9,'next explicit change completes replacement')
    local broken=sandbox{fs={[CONFIG..'.previous']='broken'}}
    check(not broken.env.preferences.enabled and broken.env.runtime.config_error,'corrupt backup also fails closed')
end)
case('settings write/rename failure preserves complete prior file',function()
    local m=sandbox();check(m.env.set_angle(8),'baseline settings')
    m.fail_write=true;check(not m.env.set_angle(12),'write fails');check(m.env.preferences.angle==8 and m.files[CONFIG].angle==8,'old preference retained')
    m.fail_write=false;m.fail_rename=true;check(not m.env.set_angle(11),'replace fails')
    check(m.files[CONFIG].angle==8 and m.env.preferences.angle==8,'old file restored')
    check(m.files[CONFIG..'.tmp']==nil,'temporary file removed')
end)
case('denied compatibility fails before loading or changing base',function()
    local denied=sandbox();denied.map=true;denied.deny=true
    check(not denied.env.enable_step(),'unsupported runtime refused')
    check(denied.loads==0 and #denied.commands==0,'unsupported environment untouched')
    local m=sandbox();m.map=true;m.env.df.global.enabler.renderer._type='renderer_opengl'
    check(not m.env.enable_step() and m.loads==0,'unsupported renderer refused')
end)
case('both redraw protections are required before activation',function()
    for _,flag in ipairs{'no_history','no_redraw'} do
        local m=sandbox();m.map=true;m[flag]=true
        check(not m.env.enable_step(),'incomplete native protection refused')
        check(not m.installs and #m.commands==0,'no hooks or base settings touched')
        check(not m.enabled and next(m.scheduled)==nil,'no partial runtime scheduled')
    end
end)
case('poll inactivity is distinguished from work duration',function()
    local m=sandbox();m.map=true;check(m.env.enable_step(),'start timing observation')
    m.clock=203;m.env.poll();local s=m.env.get_status()
    check(s.max_poll_gap_ms==203,'gap reports time between callbacks')
    check(s.max_poll_ms==1,'only the mock clock tick is callback work; idle gap is excluded')
    m.env.shutdown();m.clock=10000;check(m.env.enable_step(),'resume after inactive period')
    check(m.env.get_status().max_poll_gap_ms==203,'inactive interval is not a runtime stall')
end)
case('per-unit alternation and camera movement',function()
    local m=sandbox();m.map=true;check(m.env.enable_step(),'start')
    local u=m.citizens[1];u.pos.x=11;m.env.update_snapshot();check(m.rows:find('42 11 20 %-1 0\n')~=nil,'first foot left without retarget proof')
    u.pos.x=12;m.env.update_snapshot();check(m.rows:find('42 12 20 1 1\n')~=nil,'second foot right with retarget proof')
    m.env.df.global.window_x=4;m.env.update_snapshot();check(m.rows:find('42 8 20 1 1\n')~=nil,'camera pan retains step and proof')
    u.pos.x=100;m.env.update_snapshot();check(m.env.runtime.units[42].step==0,'teleport resets step')
    check(m.rows:find('42 96 20 1 0\n')~=nil,'teleport revokes retarget proof')
    u.flags1.on_ground=true;m.env.update_snapshot();check(m.rows=='','prone unit excluded')
    u.flags1.on_ground=false;u.race=1;m.env.update_snapshot();check(m.rows=='','other race excluded')
end)
local tested_version=sandbox().env.get_status().version
local stable_patch=tonumber(tested_version:match('^0%.2%.(%d+)$'))
local lower_events=stable_patch and stable_patch>=15
local audit_fixes=(stable_patch and stable_patch>=6) or tested_version=='0.2.6-fix.1'
    or tested_version=='0.2.7-gait.1' or tested_version=='0.2.7-far.2'
local creatures_default_on=tested_version=='0.2.5' or audit_fixes
local lower_build=tested_version=='0.2.4-lower.1' or tested_version=='0.2.4' or creatures_default_on
if tested_version=='0.2.4-ramp.1' or tested_version=='0.2.4-stairs.1' or lower_build then
case('ramp events require verified terrain, an upright actor and the same viewed floor',function()
    local m=sandbox{occupancy_snapshot=true}
    local e,u=m.env,m.citizens[1]
    e.df.tiletype={attrs={{shape=1},{shape=2},{shape=3}}}
    e.dfhack.maps={getTileType=function(pos)
        if pos.x==10 and pos.z==3 then return 2 end
        if pos.x==10 and pos.z==4 then return 3 end
        if pos.x==11 and pos.z==4 then return 1 end
    end}
    local function move(x,z)
        u.pos.x,u.pos.z=x,z
        e.update_snapshot()
    end
    m.map=true
    e.df.global.window_z=4
    check(e.enable_step(),'start ramp test')
    move(11,4)
    check(m.rows=='42 11 20 -1 0 0 100 -2 0 1\n' and m.ramp_view[3]==4,'ascent registration')
    e.update_snapshot()
    check(m.rows=='42 11 20 -1 0 0 100 -2 0 1\n','stationary snapshots keep the same event')
    m.clock=m.clock+500;e.update_snapshot()
    check(not m.ramp_view and m.rows=='42 11 20 -1 0\n','expired event is removed')
    e.df.global.window_z=3;e.update_snapshot()
    move(10,3)
    check(m.rows=='42 10 20 1 1 0 100 1 0 2\n' and m.ramp_view[3]==3,'descent continues alternation')
    e.df.global.window_x=1;e.update_snapshot()
    if lower_events then
        check(m.ramp_view and m.ramp_view[1]==1 and m.rows=='42 9 20 1 1 0 100 1 0 2\n',
            'pan preserves and reprojects a pending ramp arrival')
    else check(not m.ramp_view,'pan revokes a pending event') end
    move(11,4)
    e.df.global.window_z=4;e.update_snapshot()
    check(not m.ramp_view,'switching to the destination after crossing does not replay the step')
    u.flags1.projectile=true
    e.df.global.window_z=3;e.update_snapshot();move(10,3)
    check(not m.ramp_view,'falling onto a ramp does not create a step')
    u.flags1.projectile=false;e.update_snapshot()
    e.df.global.window_z=4;e.update_snapshot();move(10,4)
    check(not m.ramp_view,'vertical-only move does not create a ramp step')
    move(9,3);move(10,4)
    check(not m.ramp_view,'an arbitrary diagonal floor change does not create a ramp step')
end)
end

if tested_version=='0.2.4-stairs.1' or lower_build then
case('connected stairs generate directional steps only on arrival in the main view',function()
    local m=sandbox{occupancy_snapshot=true}
    local e,u=m.env,m.citizens[1]
    local shapes={[3]=4,[4]=6,[5]=5}
    e.df.tiletype={attrs={{shape=1},{shape=2},{shape=3},{shape=4},{shape=5},{shape=6}}}
    e.dfhack.maps.getTileType=function(pos)
        return pos.x==10 and pos.y==20 and shapes[pos.z] or 1
    end
    local function view(z) e.df.global.window_z=z;e.update_snapshot() end
    local function move(z) u.pos.z=z;e.update_snapshot() end
    m.map=true
    e.df.global.window_z=4
    check(e.enable_step(),'start stair test')
    move(4)
    check(m.rows=='42 10 20 -1 0 0 100 0 0 1 1\n' and m.ramp_view[3]==4,'up stair to up/down stair')
    view(5);move(5)
    check(m.rows=='42 10 20 1 1 0 100 0 0 2 1\n','up/down stair to down stair')
    view(4);move(4)
    check(m.rows=='42 10 20 -1 1 0 100 0 0 3 -1\n','direction changes without resetting step parity')
    view(5);view(4)
    check(not m.ramp_view,'changing floors revokes an unconsumed stair event')
    move(3)
    check(not m.ramp_view,'leaving the viewed floor does not draw an arrival')
    view(3);check(not m.ramp_view,'past arrival does not restart on switch')
    shapes[4]=4;view(4);move(4)
    check(not m.ramp_view and e.runtime.units[42].step==0,'unconnected pair ignored')
    shapes[4]=6;u.flags1.projectile=true;view(3);move(3)
    check(not m.ramp_view,'falling between stairs is ignored')
    u.flags1.projectile=false;e.update_snapshot();view(5);move(5)
    check(not m.ramp_view,'a two-floor displacement is ignored')
end)
end

if lower_build then
case('only moving and unambiguous units enter the matching lower viewport snapshot',function()
    local m=sandbox{occupancy_snapshot=true,lower_steps=true}
    local e,u=m.env,m.citizens[1]
    local gps=e.df.global.gps
    local function vp() return {flag={active=true},dim_x=30,dim_y=30} end
    gps.main_viewport=vp();gps.lower_viewport={[0]=vp(),[1]=vp()}
    local v=clone(u)
    v.id=43;v.pos.z=1;m.citizens[2]=v
    u.pos.z=2
    m.map=true
    check(e.enable_step() and e.get_status().lower,'lower steps default on')
    check(#m.lower_rows==0,'stationary lower levels do not request interpolation')
    u.pos.x=11;v.pos.x=11;e.update_snapshot()
    check(m.rows=='' and m.lower_rows[1]==(lower_events and '42 11 20 -1 0 0 100 -1 0 1\n' or '42 11 20 -1 0\n')
        and m.lower_rows[2]==(lower_events and '43 11 20 -1 0 0 100 -1 0 2\n' or '43 11 20 -1 0\n'),
        'same projected coordinate kept in separate depths')
    gps.lower_viewport[0].flag.active=false;e.update_snapshot()
    check(m.lower_rows[1]=='' and m.lower_rows[2]:find('43',1,true),'inactive depth does not animate')
    local c=clone(v);c.id=45;m.citizens[3]=c;e.update_snapshot()
    check(#m.lower_rows==0,'overlapping units on one floor are excluded')
    m.citizens[3]=nil;v.pos.x=12;e.update_snapshot()
    check(m.lower_rows[2] and #m.lower_rows[2]>0,'separation restores lower motion')
    e.df.global.window_x=1;e.update_snapshot()
    if audit_fixes then
        check(m.lower_rows[2]==(lower_events and '43 11 20 1 1 0 100 -1 0 3\n' or '43 11 20 1 1\n'),
            'same-level pan reprojects pending lower movement')
        e.df.global.window_z=2;e.update_snapshot()
        check(#m.lower_rows==0,'floor changes discard pending lower movement')
        e.df.global.window_z=3;e.update_snapshot()
    else check(#m.lower_rows==0,'camera changes discard pending lower movement') end
    v.pos.x=13;e.update_snapshot()
    m.clock=m.clock+450;e.update_snapshot()
    check(#m.lower_rows==0,'lower movement expires')
    check(e.set_lower(false),'disable lower-level steps')
    v.pos.x=14;e.update_snapshot()
    check(#m.lower_rows==0 and not e.get_status().lower,'off excludes all lower actors')
    local migrated=sandbox{fs={[CONFIG]={schema=1,enabled=true,angle=8,duration=230,facing=false,creatures=true}}}
    local status=migrated.env.get_status()
    check(status.lower and status.angle==8 and status.duration_ms==230 and not status.directional_facing
        and status.creatures,'old settings acquire the default without changing saved choices')
    local reopened=sandbox{fs=m.files}
    check(not reopened.env.get_status().lower,'lower off survives a process reload')
end)
end

if lower_events then
local function creature_scene()
    local m=sandbox{occupancy_snapshot=true,lower_steps=true}
    m.map=true
    local e=m.env
    local function vp() return {flag={active=true},dim_x=30,dim_y=30} end
    e.df.global.gps.main_viewport=vp()
    e.df.global.gps.lower_viewport={[0]=vp(),[7]=vp()}
    e.df.global.window_z=10
    e.df.tiletype={attrs={[0]={shape=0},{shape=1},{shape=2},{shape=3},{shape=4},{shape=5},{shape=6}}}
    e.dfhack.maps.getTileType=function(p)
        if p.z==9 and p.x==16 then return 2 end
        if p.z==10 and p.x==16 then return 3 end
        if p.z==9 or p.z==10 or p.z==11 then return p.x==17 and 1 or 6 end
        return 1
    end
    local raws=e.df.global.world.raws.creatures.all
    raws[2]={creature_id='CAT'};raws[3]={creature_id='DOG'};raws[4]={creature_id='COW'}
    raws[5]={creature_id='DWARF',caste={{misc={adult_size=6000}}}}
    local function actor(id,race,x,z)
        return {id=id,race=race,pos={x=x,y=20,z=z},flags1={},flags2={}}
    end
    local human,cat,dog,cow=actor(91,1,10,9),actor(92,2,12,9),actor(93,3,14,9),actor(94,4,16,9)
    human.body={body_plan={body_parts={{flags={HEAD=true}},{flags={UPPERBODY=true}},
        {flags={LOWERBODY=true}},{flags={STANCE=true}},{flags={STANCE=true}},
        {flags={GRASP=true}},{flags={GRASP=true}}}},size_info={length_base=520}}
    m.citizens={human,cat,dog,cow}
    return m,e,human,cat,dog,cow
end

case('lower creatures retain their own origin, gait and serial while panning',function()
    local m,e,human,cat,dog,cow=creature_scene()
    cow.pos.z=2
    check(e.enable_step() and #m.lower_rows==0,'no stationary animal snapshots')
    for _,u in ipairs(m.citizens) do u.pos.x=u.pos.x+1;u.pos.y=19 end
    e.update_snapshot()
    check(m.rows=='' and m.actors=='' and e.get_status().snapshot_lower_units==4,'only lower rows are present')
    check(m.lower_rows[1]=='91 11 19 -1 0 1 57 -1 1 1\n92 13 19 -1 0 2 100 -1 1 2\n93 15 19 -1 0 2 100 -1 1 3\n',
        'tall humanoid lean and pet hops carry source deltas')
    check(m.lower_rows[2]=='' and m.lower_rows[8]=='94 17 19 -1 0 3 100 -1 1 4\n','deep ordinary animal is smooth only')
    local start=m.clock
    for dx=1,4 do
        e.df.global.window_x=dx;e.df.global.window_y=dx+1;e.update_snapshot()
        check(m.lower_rows[1]:find(('92 %d %d -1 0 2 100 -1 1 2\n'):format(13-dx,18-dx),1,true),
            'pan reprojects cat without replay')
        check(m.lower_rows[8]==('94 %d %d -1 0 3 100 -1 1 4\n'):format(17-dx,18-dx),
            'pan reprojects smooth creature without replay')
    end
    cow.pos.y=20;e.update_snapshot()
    check(m.lower_rows[8]=='94 13 15 1 1 3 100 0 -1 5\n','new confirmed step receives a fresh serial')
    m.clock=start+399;e.update_snapshot()
    check(m.lower_rows[1]=='' and m.lower_rows[8]~='','events expire independently at 400 ms')
    cow.pos.x=20;e.update_snapshot()
    check(#m.lower_rows==0,'large displacement cancels a pending animal step')
    check(e.set_creatures(false),'disable extra poses')
    e.update_snapshot()
    for _,u in ipairs(m.citizens) do u.pos.x=u.pos.x-1 end
    e.update_snapshot()
    check(m.lower_rows[1]=='91 6 14 -1 0 3 100 1 0 6\n92 8 14 -1 0 3 100 1 0 7\n93 10 14 -1 0 3 100 1 0 8\n',
        'creatures off preserves smooth movement without extra poses')
    check(e.set_lower(false),'disable lower floor')
    cow.pos.x=18;e.update_snapshot()
    check(#m.lower_rows==0 and not e.runtime.sampling_cache.smooth[94],'lower off drops deep records')
end)

case('creatures arrive on connected stairs and ramps with the correct gait',function()
    local m,e,human,cat,dog,cow=creature_scene()
    dog.pos.z=11
    check(e.set_lower(false) and e.enable_step(),'lower off still permits main arrivals')
    for _,u in ipairs(m.citizens) do u.pos.z=10 end
    cow.pos.x=17;e.update_snapshot()
    local rows='91 10 20 -1 0 1 57 0 0 1 1\n92 12 20 -1 0 2 100 0 0 2 1\n'
        ..'93 14 20 -1 0 2 100 0 0 3 -1\n94 17 20 -1 0 3 100 -2 0 4\n'
    check(m.rows==rows and m.ramp_view[3]==10,'stairs retain lean and hop, smooth ramp has correct span')
    e.update_snapshot()
    check(m.rows==rows,'stationary arrival retains the original event')
    cow.pos.x=18;e.update_snapshot()
    check(not m.rows:find('94 ',1,true) and m.actors:find('94 18 20 1\n',1,true)
        and not e.runtime.sampling_cache.smooth[94],'ordinary main movement uses occupancy only')
    m.clock=m.clock+400;e.update_snapshot()
    check(m.rows=='91 10 20 -1 0 1 57\n92 12 20 -1 0 2\n93 14 20 -1 0 2\n','main actor format remains compact')
    check(e.set_creatures(false),'disable extra poses for stair arrival')
    cat.pos.z=9;e.update_snapshot();cat.pos.z=10;e.update_snapshot()
    check(m.rows=='92 12 20 -1 0 3 100 0 0 5 1\n','disabled poses still use a smooth stair arrival')
    m.clock=m.clock+400;e.update_snapshot()
    check(m.rows=='' and next(e.runtime.sampling_cache.smooth)==nil,'expired arrivals leave no ordinary actor cache')
end)

case('lower occupancy, airborne units and offscreen animals remain protected',function()
    local m,e,_,cat,_,cow=creature_scene()
    cat.pos.x=15
    cow.flags1.caged=true
    for i=1,200 do m.citizens[4+i]={id=100+i,race=4,pos={x=500+i,y=500,z=9},flags1={}} end
    check(e.enable_step(),'start occupancy checks')
    cat.pos.x=16;e.update_snapshot()
    check(#m.lower_rows==0,'a caged animal still blocks ambiguous lower tiles')
    check(not e.runtime.sampling_cache.smooth[300] and not e.runtime.units[300],'offscreen wildlife is not tracked')
    cow.flags1.caged=false;cow.pos.x=18;e.update_snapshot()
    check(#m.lower_rows==0,'a blocked arrival cannot reappear after separation')
    for _,flag in ipairs{'projectile','rider','ridden','caged','on_ground','swimming'} do
        local flags=flag=='swimming' and cow.flags2 or cow.flags1
        flags[flag]=true;cow.pos.x=19;e.update_snapshot()
        check(#m.lower_rows==0,flag..' cannot start a lower step')
        flags[flag]=false;cow.pos.x=18;e.update_snapshot()
        check(#m.lower_rows==0,flag..' does not provide a valid walking origin')
    end
    e.dfhack.maps.getTileType=function(p) return p.x==19 and 0 or 1 end
    cow.pos.x=19;e.update_snapshot()
    check(#m.lower_rows==0,'flight through empty space is not treated as walking')
    cow.pos.x=18;e.update_snapshot()
    check(#m.lower_rows==0,'landing after flight is not treated as a ground step')
    cow.pos.z=10;e.update_snapshot()
    check(m.rows=='' and not m.ramp_view,'unconnected floor change cannot start an arrival')
end)

case('smooth animals retain adjacent-floor history at both viewport edges',function()
    local m,e,_,_,_,cow=creature_scene()
    m.citizens={cow}
    cow.pos.z=11;cow.pos.x=17
    e.df.global.window_z=9
    e.df.global.window_x=18
    check(e.enable_step(),'start with an offscreen animal two floors up')
    check(not e.runtime.sampling_cache.smooth[94],'irrelevant upper floors have no cache entries')
    cow.pos.z=10;e.update_snapshot()
    check(e.runtime.sampling_cache.smooth[94]~=nil,'immediately adjacent floor retained within margin')
    cow.pos.z=9;cow.pos.x=16;e.df.global.window_x=15;e.update_snapshot()
    check(m.rows=='94 1 20 -1 0 3 100 1 0 1\n','smooth descent from an initially offscreen upper tile')
    e.df.global.window_z=10;e.df.global.window_x=0
    cow.pos.z=2;cow.pos.x=30;e.update_snapshot()
    cow.pos.x=29;e.update_snapshot()
    check(m.lower_rows[8]=='94 29 20 -1 0 3 100 1 0 2\n','an eighth-floor arrival keeps its origin just outside the edge')
end)

case('pan through creature arrivals reprojects both stairs and ramps without replay',function()
    local m,e,_,cat,dog,cow=creature_scene()
    dog.pos.z=11
    check(e.enable_step(),'start moving camera')
    e.df.global.window_x=2;e.df.global.window_y=1
    cat.pos.z=10;dog.pos.z=10;cow.pos.z=10;cow.pos.x=17
    e.update_snapshot()
    check(m.rows=='92 10 19 -1 0 2 100 0 0 1 1\n93 12 19 -1 0 2 100 0 0 2 -1\n94 15 19 -1 0 3 100 -2 0 3\n',
        'pan during arrival preserves both directions')
    e.df.global.window_x=4;e.update_snapshot()
    check(m.rows=='92 8 19 -1 0 2 100 0 0 1 1\n93 10 19 -1 0 2 100 0 0 2 -1\n94 13 19 -1 0 3 100 -2 0 3\n',
        'pan during an active event retains the serial')
    e.df.global.window_x=18;e.update_snapshot()
    check(not m.ramp_view,'events outside the viewport are discarded even inside the actor margin')
    e.df.global.window_x=0;e.update_snapshot()
    check(not m.ramp_view,'panning back cannot replay a discarded arrival')
    e.df.global.window_z=11;e.update_snapshot()
    cow.pos.z=9;cow.pos.x=16;e.df.global.window_z=9;e.update_snapshot()
    check(not m.ramp_view and m.actors:find('94 16 19 1\n',1,true),'switching floors cannot synthesize an arrival')
end)
end

if audit_fixes then
case('nonwalking dwarves are occupancy-only on the main floor',function()
    local m=sandbox{occupancy_snapshot=true};m.map=true
    local e,u=m.env,m.citizens[1]
    check(e.enable_step() and e.get_status().snapshot_units==1,'standing dwarf is animated')
    for _,flag in ipairs{'projectile','rider','ridden','caged','on_ground'} do
        u.flags1[flag]=true;e.update_snapshot()
        check(e.get_status().snapshot_units==0 and #m.actors>0,flag..' stays in occupancy only')
        u.flags1[flag]=false
    end
    u.flags2.swimming=true;e.update_snapshot()
    check(e.get_status().snapshot_units==0 and #m.actors>0,'swimming does not receive walking pose')
    u.flags2.swimming=false;e.update_snapshot()
    check(e.get_status().snapshot_units==1,'ordinary stepping resumes after swimming')
end)
end

case('atomic occupancy includes overlapping animals and preserves citizen wire format',function()
    local m=sandbox{occupancy_snapshot=true};m.map=true
    local dwarf={id=42,race=0,pos={x=10,y=20,z=3},flags1={}}
    local cat={id=900,race=1,pos={x=10,y=20,z=3},flags1={}}
    local elsewhere={id=901,race=1,pos={x=10,y=20,z=4},flags1={}}
    m.citizens={dwarf};m.env.df.global.world.units={active={dwarf,cat,elsewhere}}
    check(m.env.enable_step(),'start occupancy-aware native')
    check(m.rows:match('^42 10 20 1 0\n$'),'citizen snapshot format stays compatible')
    check(m.actors:find('42 10 20 1\n',1,true) and m.actors:find('900 10 20 1\n',1,true),'overlapping citizen and animal are in one snapshot')
    check(not m.actors:find('901',1,true),'other z level is excluded')
end)
case('viewport occupancy culling preserves global parity and reused records',function()
    local m=sandbox{occupancy_snapshot=true};m.map=true
    m.env.df.global.gps.main_viewport={dim_x=30,dim_y=30}
    local dwarf=m.citizens[1];local animal={id=900,race=1,pos={x=500,y=500,z=3},flags1={}}
    m.env.df.global.world.units={active={dwarf,animal}}
    check(m.env.enable_step(),'start bounded snapshot')
    local record=m.env.runtime.units[42]
    check(not m.actors:find('900',1,true),'offscreen animal omitted')
    animal.pos.x=33;animal.pos.y=20;m.env.update_snapshot()
    check(m.actors:find('900 33 20 1\n',1,true),'four tile border included')
    animal.pos.x=34;m.env.update_snapshot();check(not m.actors:find('900',1,true),'outside border excluded')
    dwarf.pos.x=500;m.env.update_snapshot();dwarf.pos.x=501;m.env.update_snapshot()
    check(m.env.runtime.units[42]==record and record.step==1,'offscreen step tracked in same table')
    m.env.df.global.window_x=490;m.env.update_snapshot()
    check(record.step==1 and m.actors:find('42 11 20 1\n',1,true),'pan admits dwarf immediately without parity reset')
    m.citizens={};m.env.df.global.world.units.active={animal}
    m.env.update_snapshot();check(m.env.runtime.units[42]==nil,'departed records removed')
end)
case('large population snapshot comparison',function()
    local baseline=archive..'/audit1/dwarf-walking.lua'
    local results={}
    for _,which in ipairs{'baseline','optimized'}do
        local m=sandbox{occupancy_snapshot=true,script_path=which=='baseline' and baseline or nil};m.map=true
        m.env.df.global.gps.main_viewport={dim_x=64,dim_y=64}
        m.citizens={};local actors={}
        for i=1,10000 do
            local u={id=i,race=0,pos={x=i<=100 and i%60 or 500+i%100,y=i<=100 and math.floor(i/60) or 500,z=3},flags1={}}
            m.citizens[i]=u;actors[i]=u
        end
        m.env.df.global.world.units={active=actors};assert(m.env.enable_step())
        local start=os.clock();for i=1,12 do m.env.update_snapshot()end
        results[which]={ms_per_poll=(os.clock()-start)*1000/12,actor_wire_bytes=#m.actors,citizen_wire_bytes=#m.rows,rows=m.rows}
        check(m.env.runtime.units[10000]~=nil,'global citizen record retained')
    end
    check(results.optimized.actor_wire_bytes<results.baseline.actor_wire_bytes/10,'offscreen serialization sharply reduced')
    check(results.optimized.citizen_wire_bytes<results.baseline.citizen_wire_bytes/10,'offscreen citizen serialization reduced')
    for line in results.optimized.rows:gmatch('([^\n]+)\n')do
        check(('\n'..results.baseline.rows):find('\n'..line..'\n',1,true)~=nil,'visible citizen row matches baseline exactly')
    end
    results.optimized.rows=nil;results.baseline.rows=nil
    print('synthetic population10000 '..real_json.encode(results))
    benchmarks.population10000=results
end)
local sampling_baseline=archive..'/sampling-perf2-baseline/dwarf-walking.lua'
local sampling_baseline_file=io.open(sampling_baseline,'rb')
if sampling_baseline_file then sampling_baseline_file:close()end
if sampler_path or sampling_baseline_file then case('sampling differential across movement membership and lifecycle transitions',function()
    local a=sandbox{occupancy_snapshot=true,script_path=sampling_baseline}
    local b=sandbox{occupancy_snapshot=true}
    if creatures_default_on then assert(b.env.set_creatures(false)) end
    local function prepare(m,step)
        m.map=true
        if not m.test_actors then
            m.test_actors={}
            for i=1,40 do m.test_actors[i]={id=i,race=i%5==0 and 1 or 0,pos={},flags1={}}end
        end
        local members,active={},{}
        for i,u in ipairs(m.test_actors)do
            u.pos.x=10+(i*7+math.floor(step/(i%4+1)))%65
            u.pos.y=5+(i*3+math.floor(step/5))%40
            u.pos.z=step%19==0 and 4 or 3
            if i%11==0 then u.pos.x=-1 end
            if i%17==0 then u.pos.x=1000+step end
            u.active=(step+i)%29~=0
            u.flags1.on_ground=(step+i)%13==0;u.flags1.caged=(step+i)%23==0
            u.resident=i%7==0
            if i%6~=0 and (step+i)%31~=0 then members[#members+1]=u else u.resident=false end
            if (step+i)%37~=0 then active[#active+1]=u end
        end
        -- getCitizens() operates on active-vector membership, not an old roster.
        local present={};for _,u in ipairs(active)do present[u]=true end
        local filtered={};for _,u in ipairs(members)do if present[u]then filtered[#filtered+1]=u end end
        m.citizens=filtered;m.env.df.global.world.units={active=active}
        m.env.df.global.window_x=step%17;m.env.df.global.window_y=step%9
        m.env.df.global.window_z=step%19==0 and 4 or 3
        m.env.df.global.gps.main_viewport=step%23==0 and {} or {dim_x=30,dim_y=25}
    end
    for step=1,160 do
        prepare(a,step);prepare(b,step)
        if step==1 then assert(a.env.enable_step());assert(b.env.enable_step())
        else a.env.update_snapshot();b.env.update_snapshot()end
        check(a.rows==b.rows,'citizen wire equals original at step '..step)
        check(a.actors==b.actors,'all-actor wire equals original at step '..step)
        check(a.env.runtime.changes==b.env.runtime.changes,'parity change count equals original')
        local n1,n2=0,0
        for id,u in pairs(a.env.runtime.units)do
            n1=n1+1;local v=b.env.runtime.units[id]
            check(v and u.x==v.x and u.y==v.y and u.z==v.z and u.step==v.step,'all global tracking fields equal')
        end
        for _ in pairs(b.env.runtime.units)do n2=n2+1 end
        check(n1==n2,'departed units removed immediately')
        if step==80 then a.env.shutdown();b.env.shutdown();assert(a.env.enable_step());assert(b.env.enable_step())end
    end
end)end
case('legacy preferences upgrade to the clearer visual duration',function()
    local m=sandbox{fs={[CONFIG]={schema=1,enabled=false,angle=7.5}}}
    check(m.env.preferences.duration==200 and m.env.preferences.angle==7.5 and not m.env.preferences.enabled,'legacy angle/off preserved with duration default')
    check(m.files[CONFIG].duration==nil,'loading does not rewrite the legacy file')
end)
case('duration bounds, persistence and failed writes roll back native rate',function()
    local m=sandbox();m.map=true;check(m.env.enable_step(),'start with timing')
    for _,v in ipairs{99,301,200.5,math.huge,0/0,'slow'} do check(not m.env.set_duration(v),'invalid duration refused') end
    check(m.writes==0 and m.duration==200,'invalid duration leaves state untouched')
    check(m.env.set_duration(100) and m.env.set_duration(300),'duration endpoints accepted')
    check(m.files[CONFIG].duration==300,'duration saved')
    m.fail_write=true;check(not m.env.set_duration(180),'failed save reported')
    check(m.duration==300 and m.env.preferences.duration==300,'native duration rolled back')
    m.fail_write=false;m.fail_duration=true;check(not m.env.set_duration(220),'native failure reported')
    check(m.files[CONFIG].duration==300,'native failure does not write preferences')
end)
case('invalid stored duration disables autostart',function()
    for _,v in ipairs{99,301,123.5,'200'} do
        local m=sandbox{fs={[CONFIG]={schema=1,enabled=true,angle=10,duration=v}}}
        check(not m.env.preferences.enabled and m.env.runtime.config_error,'invalid stored duration fails closed')
    end
end)
case('angle validation does not write invalid input',function()
    local m=sandbox();for _,v in ipairs{-1,15,math.huge,0/0,'ten'} do check(not m.env.set_angle(v),'invalid angle') end
    check(m.writes==0,'invalid inputs do not save')
    check(m.env.set_angle(0) and m.env.set_angle(14),'supported endpoints')
end)
case('external disable is respected; command import does not restart it',function()
    local m=sandbox();m.map=true;check(m.env.enable_step(),'start')
    m.base.enabled=false;m.enabled=false;m.clock=m.clock+500;m.env.poll()
    check(not m.env.runtime.active and not m.base.enabled,'external off not overridden')
    m.reload();check(not m.enabled and not m.base.enabled,'reimport does not auto-enable')
    check(m.env.set_preference(true) and m.enabled,'explicit on resumes')
end)
case('known slot reset can recover; foreign slot stops safely',function()
    local m=sandbox();m.map=true;check(m.env.enable_step(),'start')
    m.enabled=false;m.clock=m.clock+500;m.env.poll();check(m.enabled and m.env.runtime.active,'known slots recover')
    m.unhealthy=true;m.clock=m.clock+500;m.env.poll();check(not m.enabled and not m.env.runtime.active,'foreign slots stop')
    check(m.env.runtime.error:find('foreign SDL slot',1,true),'reason retained')
end)
case('external flip or lower-level changes stop safely',function()
    for _,name in ipairs{'flip','zlevel'} do
        local m=sandbox();m.map=true;check(m.env.enable_step(),'start')
        m.base[name]=name=='flip' and not m.expected_flip or name=='zlevel';m.clock=m.clock+500;m.env.poll()
        check(not m.env.runtime.active and not m.enabled,'unsafe upstream option stops rotation')
        check(m.env.runtime.error:find('changed externally',1,true),'reason retained')
    end
end)
-- Exercise the shipped DFHack alias resolver and flag parser themselves. The
-- game services remain fake; this does not connect to or operate a DF process.
local function official_script_loader(model)
    local directory=library_path or (dfhack.getDFPath and dfhack.getDFPath()..'/hack')
    assert(directory,'A DFHack library directory is required for alias regression')
    local source_file=directory..'/lua/dfhack.lua'
    local file=assert(io.open(source_file,'rb'));local source=file:read('*a');file:close()
    local start=assert(source:find('-- Command scripts',1,true))
    local finish=assert(source:find('\nfunction dfhack.current_script_name()',start,true))
    local source_block=source:sub(start,finish-1)
    local env=model.env
    local canonical=script_path:gsub('\\','/')
    local legacy=canonical:gsub('/dwarf%-walking%.lua$','/dwarf-step.lua')
    check(canonical~=legacy,'Distinct entrypoint files')
    env.dfhack.internal={scripts={},findScript=function(name)
        if name=='dwarf-walking.lua' then return canonical end
        -- The removed legacy command must not resolve.
    end}
    env.dfhack.filesystem.mtime=function()return 1 end
    env.dfhack.pcall=pcall
    local require_service=env.require
    env.require=function(name)
        if name=='helpdb' then return {has_tag=function()return false end} end
        return require_service(name)
    end
    env.defclass=function()
        local class={};class.__index=class
        return setmetatable(class,{__call=function(self,path)
            local value=setmetatable({},self);value:init(path);return value
        end})
    end
    assert(load('local base_env=...;\n'..source_block,'@'..source_file..':command-loader','t',env))(env)
    local reqscript=env.reqscript
    env.reqscript=function(name)
        if name=='internal/dwarf-step/anvilweave' then return model.bridge end
        return reqscript(name)
    end
    return env.dfhack,legacy,canonical
end
case('optional facing defaults migration persistence and live rollback',function()
    local m=sandbox();check(m.env.preferences.facing==true,'new installations default to facing on')
    m.map=true;assert(m.env.enable_step());check(m.base.flip and m.env.isEnabled(),'facing on while Walking stays on')
    assert(m.env.set_facing(false));check(not m.base.flip and m.env.isEnabled(),'turning facing off preserves walking')
    assert(m.env.set_angle(6));assert(m.env.set_duration(240));assert(m.env.set_preference(false))
    check(m.files[CONFIG].facing==false,'other setters retain disabled facing')
    local n=sandbox{fs=m.files};check(n.env.preferences.facing==false,'disabled facing survives restart')
    n.map=true;assert(n.env.enable_step());check(not n.base.flip,'restart respects disabled facing')
    n.fail_write=true;local ok=n.env.set_facing(true);check(not ok and not n.base.flip and not n.env.preferences.facing,'write failure rolls back live facing')
    n.fail_write=false;n.fail_command='smooth-movement flip on'
    check(not n.env.set_facing(true) and not n.env.preferences.facing and not n.base.flip,'command failure preserves facing')
    assert(n.env.set_facing(true));check(n.base.flip and n.env.preferences.facing,'re-enable works immediately')
    check(not n.env.set_facing('on'),'nonboolean API input is rejected')
    local legacy=sandbox{fs={[CONFIG]={schema=1,enabled=false,angle=8,duration=240}}}
    check(legacy.env.preferences.facing and not legacy.env.preferences.enabled,'legacy config defaults facing on without enabling whole mod')
    local invalid=sandbox{fs={[CONFIG]={schema=1,enabled=true,angle=8,duration=240,facing='false'}}}
    check(not invalid.env.preferences.enabled and invalid.env.runtime.config_error,'invalid facing config disables auto-start')
end)
if sandbox().env.set_far then case('far view is optional, persistent, and rolls back when writing fails',function()
    local m=sandbox()
    m.map=true
    check(m.env.enable_step() and m.far==false and not m.env.get_status().far,'defaults to full animation')
    check(m.env.set_far(true) and m.far and m.files[CONFIG].far,'applies and saves')
    m.fail_write=true
    check(not m.env.set_far(false) and m.far and m.env.get_status().far,'failed write rolls back')
    m.fail_write=false
    check(not m.env.set_far('on') and m.far,'invalid setting does not apply')
    local restored=sandbox({fs=m.files})
    restored.map=true
    check(restored.env.enable_step() and restored.far,'reloads saved choice')
end) end
if sandbox().env.set_creatures then case('optional creature stepping filters units and preserves preferences',function()
    local m=sandbox{occupancy_snapshot=true}
    local e=m.env
    m.map=true
    e.df.global.gps.main_viewport={dim_x=30,dim_y=30}
    local creatures=e.df.global.world.raws.creatures.all
    creatures[1]={creature_id='HUMAN'}
    creatures[2]={creature_id='CAT'}
    creatures[3]={creature_id='DOG'}
    creatures[4]={creature_id='BIRD_CHICKEN'}
    local humanoid_parts={{flags={HEAD=true}},{flags={UPPERBODY=true}},{flags={LOWERBODY=true}},
        {flags={STANCE=true}},{flags={STANCE=true}},{flags={GRASP=true}},{flags={GRASP=true}}}
    for race=1,4 do
        m.citizens[#m.citizens+1]={id=100+race,race=race,caste=0,pos={x=11+race,y=20,z=3},
            flags1={},flags2={},resident=true,body={body_plan={body_parts=race==1 and humanoid_parts or {}},
                size_info={length_base=390}}}
    end
    check(e.enable_step() and e.get_status().creatures==creatures_default_on,'creature expansion has the expected default')
    check(e.get_status().snapshot_units==(creatures_default_on and 4 or 1),'default snapshot matches the setting')
    check(e.set_creatures(true),'enable creature expansion')
    e.update_snapshot()
    check(e.get_status().snapshot_extra_creatures==3,'only the supported additional creatures enter snapshot')
    check(m.rows:find('101 12 20 1 0 1\n',1,true),'human uses humanoid gait')
    check(m.rows:find('102 13 20 1 0 2\n',1,true),'cat uses quadruped gait')
    check(m.rows:find('103 14 20 1 0 2\n',1,true),'dog uses quadruped gait')
    check(not m.rows:find('104 ',1,true) and m.actors:find('104 ',1,true),'other species still count for overlap')
    m.citizens[2].flags1.rider=true
    m.citizens[3].flags2.swimming=true
    m.citizens[4].flags1.projectile=true
    e.update_snapshot()
    check(e.get_status().snapshot_extra_creatures==0,'riders, swimmers and airborne creatures are excluded')
    m.citizens[2].flags1.rider=false
    m.citizens[2].pos.x=13
    e.update_snapshot()
    m.citizens[2].pos.x=14
    e.update_snapshot()
    check(m.rows:find('101 14 20 -1 0 1\n',1,true),'walking humanoid changes its step side')
    if tested_version=='0.2.3-creatures.3' or tested_version=='0.2.3'
        or tested_version=='0.2.4-ramp.1' or tested_version=='0.2.4-stairs.1' or lower_build then
        creatures[5]={creature_id='CUSTOM_PERSON'}
        -- This world uses a smaller dwarf body size than vanilla.
        creatures[6]={creature_id='DWARF',caste={{misc={adult_size=6000}}}}
        e.runtime.sampling_cache=nil
        local function person(id,caste,x,length,parts)
            return {id=id,race=5,caste=caste,pos={x=x,y=20,z=3},flags1={},flags2={},
                body={body_plan={body_parts=parts},size_info={length_base=length}}}
        end
        m.citizens[6]=person(105,0,16,391,humanoid_parts)
        m.citizens[7]=person(106,0,17,520,humanoid_parts)
        m.citizens[8]=person(107,0,18,1800,humanoid_parts)
        m.citizens[9]=person(108,1,19,400,{{flags={STANCE=true}},{flags={STANCE=true}}})
        e.update_snapshot()
        check(m.rows:find('105 16 20 1 0 1\n',1,true),'dwarf-size humanoid keeps full lean')
        check(m.rows:find('106 17 20 1 0 1 57\n',1,true),'unlisted taller humanoid uses smaller lean')
        check(m.rows:find('107 18 20 1 0 1 45\n',1,true),'very tall humanoid retains the minimum visible lean')
        check(not m.rows:find('108 ',1,true),'different nonhumanoid caste stays excluded')
    end
    check(e.set_duration(220) and e.set_facing(false),'other options still apply')
    local restored=sandbox{fs=m.files}
    check(restored.env.get_status().creatures and not restored.env.get_status().directional_facing,
        'creature selection survives other changes and a reload')
    m.fail_write=true
    check(not e.set_creatures(false) and e.get_status().creatures,'failed save keeps current preference')
    m.fail_write=false
    check(e.set_creatures(false),'turn off the extension')
    e.update_snapshot()
    check(e.get_status().snapshot_units==1 and e.isEnabled(),'base dwarf stepping remains active')
    local reopened=sandbox{fs=m.files}
    check(not reopened.env.get_status().creatures,'explicitly disabled expansion survives a process reload')
    local legacy=sandbox{fs={[CONFIG]={schema=1,enabled=true,angle=8,duration=230,facing=false,lower=false}}}
    local status=legacy.env.get_status()
    check(status.creatures==creatures_default_on and status.angle==8 and status.duration_ms==230 and
        not status.directional_facing and (not lower_build or not status.lower),'missing creature preference uses the default')
end) end
case('canonical command works and removed legacy entry cannot resolve',function()
    local m=sandbox{skip_load=true}
    local api,legacy_path,canonical_path=official_script_loader(m)
    check(not pcall(api.reqscript,'dwarf-step'),'Removed command is not discoverable')
    local a=api.reqscript('dwarf-walking')
    check(a==api.reqscript('dwarf-walking'),'Canonical runtime is reused')
    check(api.internal.scripts[canonical_path].env==a,'Canonical module owns the runtime')
    check(not api.internal.scripts[legacy_path],'No legacy alias environment remains')
    check(m.loads==0,'Discovery at title loads no native module')
    m.map=true;api.enable_script('dwarf-walking',true)
    check(a.isEnabled() and m.loads==1 and m.installs==1,'Canonical enable starts once')
    api.enable_script('dwarf-walking',true)
    check(m.loads==1 and m.installs==1,'Repeated enable is idempotent')
    local callbacks=0;for _ in pairs(m.scheduled)do callbacks=callbacks+1 end
    check(callbacks==1,'Exactly one sampling callback is scheduled')
    api.run_script('dwarf-walking','angle','6')
    check(a.preferences.angle==6,'Canonical angle works')
    api.run_script('dwarf-walking','duration','250')
    check(a.preferences.duration==250,'Canonical duration works')
    api.run_script('dwarf-walking','facing','off');check(not a.preferences.facing and a.isEnabled(),'canonical facing off preserves Walking')
    api.run_script('dwarf-walking','facing','on');check(a.preferences.facing,'canonical facing on works')
    check(not pcall(api.run_script,'dwarf-walking','facing','invalid'),'invalid facing argument fails')
    api.run_script('dwarf-walking','status')
    check(m.loads==1,'Status preserves the active native component')
    check(not pcall(api.run_script,'dwarf-step','off'),'Removed command cannot alter settings')
    check(a.isEnabled(),'Rejected legacy command does not disable the mod')
    api.enable_script('dwarf-walking',false)
    check(not a.isEnabled() and next(m.scheduled)==nil,'Canonical disable clears callbacks')
    api.run_script('dwarf-walking','on');check(a.preferences.enabled,'Canonical on persists')
    api.run_script('dwarf-walking','off');check(not a.preferences.enabled,'Canonical off persists')
end)

if stable_patch and stable_patch>=12 then
    if stable_patch>=16 then
        case('no native fallback without AW, even on a previously approved host',function()
            for _,release in ipairs{'53.17-r1','53.17-r2'} do
                local model=sandbox{skip_load=true,no_aw=true}
                model.hack_version=release
                model.reload()
                check(model.loads==0 and not next(model.commands),'title stays inert')
                model.map=true
                local env=model.env
                env.dfhack.onStateChange.dwarf_step(env.SC_MAP_LOADED)
                local s=env.get_status()
                check(not s.enabled and s.renderer_mode=='unsupported','inactive without AW '..release)
                check(not env.enable_step() and model.loads==0 and not model.installs,'no unverified renderer')
                check(not model.base.enabled and not next(model.scheduled),'no local frame driver')
            end
        end)
    end
    local tests=DWARF_WALKING_TEST_ROOT..'/tests/lua/cooperation.lua'
    assert(loadfile(tests))(sandbox,case,check,CONFIG,script_path,tested_version)
    if os.getenv('ANVILWEAVE_SCRIPTS') then
        assert(loadfile(DWARF_WALKING_TEST_ROOT..'/tests/lua/compatibility.lua'))(sandbox,case,check)
    end
end

local report={passed=true,checks=checks,cases=cases,source=script_path,sampler=sampler_path,benchmarks=benchmarks}
real_json.encode_file(report,output_path)
print(real_json.encode(report))
