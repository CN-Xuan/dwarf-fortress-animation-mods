-- Optional integration. Point ANVILWEAVE_SCRIPTS at AW's scripts_modinstalled directory.
local sandbox,case,check=...
local root=assert(os.getenv('ANVILWEAVE_SCRIPTS'))
local function setup(release,plugin,simulate_upgrade,provider,game)
    local model=sandbox{skip_load=true}
    model.hack_version=release
    model.df_version=game and 'v0.'..game..' win64 STEAM' or nil
    local env=model.env
    local api=env.dfhack
    if provider then
        env.io={open=function(path,mode)
            if provider~='missing' and mode=='rb' and
                    path==root:gsub('\\','/')..'/internal/anvilweave/unit-renderer-v1/dwarf-step-native.dll' then
                return {close=function() end}
            end
        end}
    end
    env.df.global.world.frame_counter=0
    local modules,timers,serial={},{},0
    env.SC_PAUSED,env.SC_UNPAUSED=104,105
    api.isSiteLoaded=api.isMapLoaded
    api.persistent={getSiteData=function(_,v) return v end}
    local find,run=api.findScript,api.run_command_silent
    api.findScript=function(name)
        if name=='anvilweave' then return root..'/anvilweave.lua' end
        return find(name)
    end
    api.run_command_silent=function(cmd,...)
        if cmd=='plug' then
            assert(select('#',...)==0)
            return 'Name State Cmds Enabled\n'..(plugin~=false and 'smooth-movement loaded 1 disabled\n' or ''),0
        end
        return run(cmd,...)
    end
    api.timeout=function(n,unit,fn)
        serial=serial+1;timers[serial]=fn;return serial
    end
    api.timeout_active=function(id,fn) timers[id]=fn end
    env.reqscript=function(name)
        if not modules[name] then
            local path=root..'/'..name..'.lua'
            if name=='internal/dwarf-step/anvilweave' then path=DWARF_WALKING_TEST_ROOT..'/scripts/anvilweave.lua' end
            if name=='internal/dwarf-step/animation-events' then path=DWARF_WALKING_TEST_ROOT..'/scripts/animation-events.lua' end
            local mod=setmetatable({dfhack_flags={module=true}},{__index=env})
            assert(loadfile(path,'t',mod))()
            -- Simulate AW's file verification result. No actual DLL is read
            -- or executed. Host, registry, plugin and feature checks are real.
            if provider and name=='internal/anvilweave/components' then
                local status=mod.status
                mod.status=function(profile)
                    if profile=='unit-renderer-v1' then
                        return provider=='invalid' and 'invalid' or 'verified'
                    end
                    return status(profile)
                end
                local report=mod.report
                mod.report=function()
                    local result=report()
                    local component=result['unit-renderer-v1']
                    if component.state=='verified' then
                        component.abi=provider~='unspecified' and
                            {walking=provider=='old' and '0.2.14' or '0.2.15'} or nil
                    end
                    return result
                end
            end
            if simulate_upgrade and name=='internal/anvilweave/host-policies' then
                local list=mod.list
                mod.list=function()
                    local rows=list()
                    local rule={df=game or '53.17',platform='windows',releases={release}}
                    table.insert(rows[simulate_upgrade],rule)
                    if provider then
                        rows['unit-renderer-v1']={rule}
                    end
                    return rows
                end
            end
            modules[name]=mod
        end
        return modules[name]
    end
    model.reload()
    function model.load()
        model.map=true
        api.onStateChange.anvilweave(env.SC_MAP_LOADED)
        api.onStateChange.dwarf_step(env.SC_MAP_LOADED)
    end
    return model,env,env.reqscript('anvilweave'),timers
end

case('r1 and r2 support native gait with a verified AW component',function()
    for _,release in ipairs{'53.17-r1','53.17-r2'} do
        local model,e,aw,timers=setup(release,true,nil,'present')
        local r=aw.compatibility('dwarf_step','53.17-r1')
        check(r.ready==1 and r.unavailable==0 and #r.changes==0,'both native hosts remain available')
        check(not next(timers) and not next(model.commands) and model.loads==0,'no title effects')
        model.load()
        local m=aw.mod('dwarf_step')
        local w=e.get_status()
        check(w.enabled and w.renderer_mode=='native_gait' and w.native.active and model.loads==1,'native path '..release)
        check(m:owns('dwarf.pose') and m:owns('dwarf.smooth_movement'),'native owns both slots')
        check(m:canUse('native_gait') and m:canUse('smooth_movement'),'two capabilities')
        check(e.set_angle(4) and e.set_duration(150) and e.set_creatures(false),'native controls')
        local peer=aw.mod('actions_probe')
        local slots={'dwarf.pose','dwarf.smooth_movement'}
        check(peer:claimMany(slots,20) and not e.isEnabled() and not model.enabled,'group handoff')
        check(peer:releaseMany(slots) and m:ownsMany(slots),'both slots returned')
        m:clear()
        check(not next(timers) and not e.isEnabled() and not next(aw.claims()),'clear is complete')
    end
end)

case('a later native host requires both profiles and the AW renderer file',function()
    if not select(3,setup('53.17-r2')).HOST_API then return end
    local model,e,aw=setup('53.17-r999',true,'smooth-movement','present')
    check(model.loads==0 and not next(model.commands),'no renderer at title')
    model.load()
    check(e.get_status().renderer_mode=='native_gait' and model.loads==1 and
        model.dll_path==root:gsub('\\','/')..'/internal/anvilweave/unit-renderer-v1/dwarf-step-native.dll','only AW path')
    check(aw.mod('dwarf_step'):canUse('native_gait'),'AW authorizes the external renderer')
    model,e=setup('53.17-r999',true,'smooth-movement','missing')
    model.load()
    check(e.get_status().renderer_mode=='smooth_movement' and model.loads==0,'missing file never loads bundled DLL')
    model,e=setup('53.17-r999',true,'fortress-lua','present')
    model.load()
    check(not e.isEnabled() and model.loads==0,'missing command approval')
end)

case('a later AW-approved host selects only basic movement',function()
    if not select(3,setup('53.17-r2')).HOST_API then return end
    for _,enabled in ipairs{true,false} do
        for _,flip in ipairs{true,false} do
            for _,z in ipairs{true,false} do
                local model,e,aw,timers=setup('53.17-r999',true,'smooth-movement')
                local r=aw.compatibility('dwarf_step','53.17-r1')
                check(r.degraded==1 and r.unavailable==1,'only the optional renderer is unavailable')
                check(not next(timers) and not next(model.commands) and model.loads==0,'title has no side effects')
                model.base={enabled=enabled,flip=flip,zlevel=z}
                model.load()
                local w=e.get_status()
                local m=aw.mod('dwarf_step')
                check(w.enabled and w.renderer_mode=='smooth_movement' and not w.native and model.loads==0,'basic only')
                check(not m:owns('dwarf.pose') and m:owns('dwarf.smooth_movement'),'only claims what it uses')
                check(not e.set_angle(4) and not e.set_duration(150) and not e.set_creatures(false),'no native controls')
                check(e.set_lower(false) and not model.base.zlevel and e.set_facing(false) and not model.base.flip,'live controls')
                e.poll()
                m:clear()
                check(not next(timers) and not e.isEnabled() and model.loads==0 and not next(aw.claims()),'no retained resources')
                check(enabled==model.base.enabled and flip==model.base.flip and z==model.base.zlevel,'settings restored')
            end
        end
    end
end)

case('missing plugin and unverified hosts stay inactive',function()
    for _,version in ipairs{'53.17-r2','53.17-r3','53.17-r2rc1','53.18-r1'} do
        local model,e,aw,timers=setup(version,false)
        model.load()
        if version=='53.17-r2' then
            check(aw.compatibility('dwarf_step').unavailable==2,'missing plugin affects both paths')
        else
            check(aw.compatibility('dwarf_step').blocked==1,'host version blocked and visible')
        end
        check(not e.isEnabled() and model.loads==0 and not next(model.commands),'no load or mutation')
        check(not next(aw.claims()) and not next(timers),'no claims or timers')
    end
end)

case('only a reviewed command profile can authorize a later basic renderer',function()
    local model,e,aw=setup('53.17-r999',true,'fortress-lua')
    if not aw.HOST_API then return end
    model.load()
    check(not e.isEnabled() and aw.compatibility('dwarf_step').blocked==1,'Lua review cannot enable movement')
    check(model.loads==0 and not next(model.commands),'unapproved build is inert')
    model,e,aw=setup('53.17-r999',true,'smooth-movement')
    model.load()
    local state=e.get_status()
    check(state.enabled and state.renderer_mode=='smooth_movement','new AW policy selects basic renderer')
    check(not state.native and model.loads==0,'future profile cannot load the native renderer')
    local m=aw.mod('dwarf_step')
    check(m:canUse('smooth_movement') and not m:canUse('native_gait'),'native pin retained')
    m:clear()
    check(not model.base.enabled and not next(aw.claims()),'settings and claims restored')
end)

case('game upgrades follow AW profiles without a new client or local native fallback',function()
    for _,v in ipairs{
        {'53.17','53.17-r2',nil,'invalid'},
        {'53.18','53.18-r1',nil,'present'},
        {'53.18','53.18-r1'},
        {'80.99','80.99-r9','smooth-movement'},
        {'80.99','80.99-r9','smooth-movement','invalid'},
    } do
        local model,e,aw=setup(v[2],true,v[3],v[4],v[1])
        -- Basic movement must not need any private renderer fields.
        e.df.global.enabler=nil
        model.load()
        local s=e.get_status()
        check(s.enabled and s.renderer_mode=='smooth_movement',v[2]..' basic mode')
        check(not s.native and not s.native_path and model.loads==0,'no DLL loaded')
        e.dfhack_flags.module=false
        check(not pcall(assert(loadfile(DWARF_WALKING_TEST_ROOT..'/scripts/dwarf-walking.lua','t',e)),'self-test')
            and model.loads==0,'manual self-test cannot bypass AW')
        aw.mod('dwarf_step'):clear()
        check(not e.isEnabled() and not model.base.enabled,'base settings restored')
    end
    local model,e=setup('80.99-r9',true,'smooth-movement','present','80.99')
    model.load()
    check(e.get_status().renderer_mode=='native_gait' and model.loads==1,'AW may approve a new game and renderer')
    model,e=setup('80.99-r9',true,nil,'present','80.99')
    model.load()
    check(not e.isEnabled() and model.loads==0 and not next(model.commands),'unknown host denied')
end)

case('non-SDL renderer uses basic mode even when an AW native file is present',function()
    local model,e,aw=setup('53.17-r2',true,nil,'present')
    e.df.global.enabler.renderer._type='renderer_opengl'
    model.load()
    check(aw.mod('dwarf_step'):canUse('native_gait'),'host and plugin checks approved')
    check(e.isEnabled() and e.get_status().renderer_mode=='smooth_movement','graphics mode checked separately')
    e.dfhack_flags.module=false
    check(not pcall(assert(loadfile(DWARF_WALKING_TEST_ROOT..'/scripts/dwarf-walking.lua','t',e)),'self-test')
        and model.loads==0,'manual self-test cannot load the renderer')
    aw.mod('dwarf_step'):clear()
end)

case('AW verification and the exact gait ABI are both required before loading a DLL',function()
    for _,provider in ipairs{'unspecified','old','present'} do
        local model,e,aw=setup('53.17-r2',true,nil,provider)
        model.load()
        check(aw.mod('dwarf_step'):canUse('native_gait'),'verified host and component')
        local s=e.get_status()
        if provider=='present' then
            check(s.enabled and s.native.version=='0.2.15' and model.loads==1,'matching ABI starts once')
        else
            check(s.enabled and s.renderer_mode=='smooth_movement' and not s.native,'basic only for '..provider)
            check(model.loads==0 and not model.installs,'ABI check before loadlib for '..provider)
            e.dfhack_flags.module=false
            check(not pcall(assert(loadfile(DWARF_WALKING_TEST_ROOT..'/scripts/dwarf-walking.lua','t',e)),'self-test')
                and model.loads==0,'manual self-test also denied')
        end
        aw.mod('dwarf_step'):clear()
    end
end)

case('basic movement startup failure rolls back and releases its slot',function()
    local model,e,aw,timers=setup('53.17-r999',true,'smooth-movement')
    if not aw.HOST_API then return end
    model.fail_command='smooth-movement zlevel on'
    model.load()
    check(not e.isEnabled() and not model.base.enabled and model.loads==0,'startup rolled back')
    check(not next(aw.claims()) and not next(timers),'no leaked timers or resources')
end)
