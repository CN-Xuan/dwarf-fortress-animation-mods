--@ module = true
-- Load one native module for both movement modes. DF mode owns a minimal
-- smooth-movement session while WALK uses the full walking sampler.
local dll='/internal/dwarf-actions/dwarf-actions-renderer.dll'
local state={active=false}

function aw_path()
    if not reqscript then return end
    local ok,file=pcall(function()
        return reqscript('internal/dwarf-actions/animation-events').renderer_path('actions')
    end)
    if ok then return file end
end

local function bundled()
    local release=dfhack.getDFHackVersion()
    return release=='53.17-r1' or release=='53.17-r2'
end

-- Both movement modes use this DLL. Refuse unreviewed builds before
-- loading it, touching the plugin, or taking over standalone Walking.
function supported()
    local os_type=tostring(dfhack.getOSType()):lower()
    local version,release=dfhack.getDFVersion(),dfhack.getDFHackVersion()
    if (os_type=='windows' or os_type=='win32' or os_type=='win64')
        and (version=='v0.53.17 win64 STEAM' or version=='53.17')
        and (bundled() or aw_path()) then return true end
    return false,'Dwarf Actions requires Windows DF 53.17 with DFHack 53.17-r1 or 53.17-r2. Detected '..
        os_type..' '..tostring(version)..' '..tostring(release)..'.'
end

function path()
    local provider=aw_path()
    if provider then return provider end
    if not bundled() then return end
    local script=dfhack.findScript('dwarf-actions')
    local directory=script and script:gsub('\\','/'):match('^(.*)/')
    return directory and directory..dll
end

local function command(...)
    local output,code=dfhack.run_command_silent(...)
    assert(code==0,output)
    return output
end

local function smooth_enabled()
    return command('smooth-movement'):find('smooth-movement: enabled',1,true)~=nil
end

function stop()
    state.active=false
    state.sample=nil
    if state.native and state.owns then
        assert(state.native.release_hooks())
        state.native.clear()
        state.owns=nil
    end
    if state.previous~=nil then
        if smooth_enabled()~=state.previous then
            command(state.previous and 'enable' or 'disable','smooth-movement')
        end
        state.previous=nil
    end
end

function update(tick)
    local now=dfhack.getTickCount()
    local vp=df.global.gps.main_viewport
    if not vp or vp.dim_x<1 or vp.dim_y<1 then return end
    local wx,wy,wz=df.global.window_x,df.global.window_y,df.global.window_z
    local w,h=vp.dim_x,vp.dim_y
    local paused=df.global.pause_state
    local _,address=df.sizeof(vp)
    local _,slot=df.sizeof(df.global.gps:_field('main_viewport'))
    local last=state.sample
    if last and last.tick==tick and last.x==wx and last.y==wy and last.z==wz and last.vp==address
        and last.w==w and last.h==h and last.paused==paused and now-last.time<150 then return end

    local units,occupancy={},{}
    local raws=df.global.world.raws.creatures.all
    local candidates=dfhack.units.getUnitsInBox(wx-4,wy-4,wz,wx+w+3,wy+h+3,wz)
    for _,u in ipairs(candidates) do
        local p=u.pos
        local x,y=p.x-wx,p.y-wy
        if p.z==wz and x>=-4 and y>=-4 and x<w+4 and y<h+4 and dfhack.units.isActive(u) then
            occupancy[#occupancy+1]=('%d %d %d 1\n'):format(u.id,x,y)
            local flags=u.flags1
            if raws[u.race].creature_id=='DWARF' and dfhack.units.isCitizen(u)
                and not (flags.on_ground or flags.caged or flags.projectile or flags.rider or flags.ridden
                    or u.flags2.swimming or dfhack.units.isDead(u)) then
                units[#units+1]=('%d %d %d 1\n'):format(u.id,x,y)
            end
        end
    end
    assert(state.native.snapshot(table.concat(units),address,slot,table.concat(occupancy),wx,wy,wz))
    state.sample={tick=tick,time=now,x=wx,y=wy,z=wz,vp=address,w=w,h=h,paused=paused}
end

function native()
    if not state.native then
        assert(supported())
        local open,err=package.loadlib(assert(path(),'Actions renderer path missing'),'luaopen_dwarf_actions_renderer')
        assert(open,err)
        local n=open()
        assert(n and n.release_hooks and n.work_snapshot_version==1 and n.lower_steps and
            n.combat_hit_pose and n.combat_attack_variants and n.combat_spear_fx and n.combat_facing
            and n.combat_dodge_passthrough and n.vanilla_work_fx and n.work_flash_fx,
            'Incompatible Actions renderer. Restart after updating.')
        state.native=n
    end
    return state.native
end

function start(tick,version)
    if state.active then return state end
    local ok,why=pcall(function()
        assert(supported())
        local renderer=df.global.enabler and df.global.enabler.renderer
        assert(renderer and tostring(renderer._type):find('renderer_2d',1,true),'Standalone Actions requires the SDL 2D renderer')
        local n=native()
        assert(n.version==version,'Actions renderer version mismatch. Restart after updating.')
        if state.previous~=nil then stop() end
        state.previous=smooth_enabled()
        if not state.previous then command('enable','smooth-movement') end
        assert(n.install())
        state.owns=true
        assert(n.set_angle(0))
        assert(n.set_duration(100))
        update(tick)
        assert(n.set_enabled(true))
        state.active=true
    end)
    if not ok then
        local restored,restore_error=pcall(stop)
        return nil,tostring(why)..(restored and '' or ('; '..tostring(restore_error)))
    end
    return state
end
