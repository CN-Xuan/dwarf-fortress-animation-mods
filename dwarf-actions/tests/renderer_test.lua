-- Standalone DF-mode renderer with an isolated plugin and native table.
local root=... or 'dwarf-actions'
local function fixture(release,platform,build,version)
    local t={loads=0,commands=0}
    local n={version=version or '0.8.1',work_snapshot_version=1,lower_steps=true,
        combat_hit_pose=true,combat_attack_variants=true,combat_spear_fx=true,combat_facing=true,
        combat_dodge_passthrough=true,vanilla_work_fx=true,work_flash_fx=true}
    function n.install() t.installed=true;return true end
    function n.release_hooks() t.installed=false;return true end
    function n.clear() end
    function n.set_angle(v) return v==0 end
    function n.set_duration(v) return v==100 end
    function n.set_enabled(v) return v and t.installed end
    local api={
        getDFVersion=function() return build or 'v0.53.17 win64 STEAM' end,
        getDFHackVersion=function() return release end,
        getOSType=function() return platform or 'windows' end,
        getTickCount=function() return 0 end,
        findScript=function() return '/mods/dwarf-actions.lua' end,
        run_command_silent=function(cmd,key)
            t.commands=t.commands+1
            if cmd=='smooth-movement' then
                return 'smooth-movement: '..(t.enabled and 'enabled' or 'disabled'),0
            end
            assert(key=='smooth-movement' and (cmd=='enable' or cmd=='disable'))
            t.enabled=cmd=='enable'
            return '',0
        end,
    }
    local env=setmetatable({dfhack=api,df={global={enabler={renderer={_type='renderer_2d'}},gps={}}},
        package={loadlib=function(path,name)
            assert(name=='luaopen_dwarf_actions_renderer' and path==(t.expected or '/mods/internal/dwarf-actions/dwarf-actions-renderer.dll'))
            t.loads=t.loads+1
            return function() return n end
        end}},{__index=_G})
    assert(loadfile(root..'/standalone/renderer.lua','t',env))()
    return env,t
end
for _,release in ipairs{'53.17-r1','53.17-r2'} do
    local renderer,t=fixture(release)
    assert(renderer.supported() and renderer.start(1,'0.8.1').active)
    assert(t.installed and t.enabled and t.loads==1)
    renderer.stop()
    assert(not t.installed and not t.enabled)
end
for _,spec in ipairs{{'53.17-r3'},{'53.17-r02'},{'53.17-r2rc1'},{'53.17-r1','linux'},
        {'53.17-r2','windows','53.18'},{'53.17-r2','windows','53.17 experimental'}} do
    local renderer,t=fixture(table.unpack(spec))
    assert(not renderer.supported() and not renderer.start(1,'0.8.1'))
    assert(not pcall(renderer.native) and t.loads==0 and t.commands==0)
end
local future,probe=fixture('53.17-r999')
local path='/mods/internal/anvilweave/unit-renderer-v1/dwarf-actions-renderer.dll'
local available=false
local aw={API=1,HOST_API=1,COMPAT_API=1,hostProfiles=function() return {['unit-renderer-v1']={}} end}
local approved={['smooth-movement']=true}
function aw.probe(spec) return {ok=approved[spec.profile]} end
future.io={open=function(file,mode)
    if available and file==path and mode=='rb' then return {close=function() end} end
end}
local events=setmetatable({},{__index=future})
assert(loadfile(root..'/../dwarf-step/scripts/animation-events.lua','t',events))()
future.reqscript=function(name)
    if name=='anvilweave' then return aw end
    assert(name=='internal/dwarf-actions/animation-events')
    return events
end
assert(not future.supported() and not pcall(future.native))
approved['unit-renderer-v1']=true
assert(not future.supported() and not pcall(future.native) and probe.loads==0)
available=true
probe.expected=path
assert(future.supported() and future.start(1,'0.8.1').active and probe.loads==1)
future.stop()

local old,t=fixture('53.17-r2','windows','53.17','0.8.0')
assert(not old.start(1,'0.8.1') and t.commands==0 and not t.installed)
print('PASS: both Actions DF releases, invalid host rejection and version mismatch')
