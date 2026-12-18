--@ module = true
-- Load one native module for both movement modes. DF mode owns a minimal
-- smooth-movement session while WALK uses the full walking sampler.
-- The renderer ABI is independent of the Lua client's release number.
local NATIVE_ABI='0.8.2'
version=NATIVE_ABI
local state={active=false}

local function resolve()
    local platform=tostring(dfhack.getOSType()):lower()
    if platform~='windows' and platform~='win32' and platform~='win64' then
        return nil,'The Actions renderer requires Windows.'
    end
    if not dfhack.findScript('anvilweave') then return nil,'Install AnvilWeave with verified renderers.' end
    local aw=reqscript('anvilweave')
    if aw.API~=1 or aw.HOST_API~=1 or aw.COMPAT_API~=1 or aw.COMPONENT_API~=1
            or type(aw.smoothMovement)~='function' then
        return nil,'Update AnvilWeave to a version with renderer verification.'
    end
    local component=aw.components()['unit-renderer-v1']
    if not component or component.state~='verified' then
        return nil,'AnvilWeave renderer: '..tostring(component and component.state or 'missing')
    end
    if type(component.abi)~='table' or component.abi.actions~=NATIVE_ABI then
        return nil,'AnvilWeave has no verified Actions renderer for ABI '..NATIVE_ABI..'.'
    end
    -- renderer_path verifies both exact host profiles and the fixed AW file.
    -- Also require the actual DFHack plugin, even for a direct native() call.
    local file=reqscript('internal/dwarf-actions/animation-events').renderer_path('actions')
    if not file then return nil,'AnvilWeave has not verified the renderer on this host.' end
    if aw.probe{plugins={['smooth-movement']={}}}.ok~=true then
        return nil,'The smooth-movement plugin is unavailable.'
    end
    if state.path and state.path~=file then return nil,'AnvilWeave renderer changed. Restart DFHack.' end
    local renderer=df.global.enabler and df.global.enabler.renderer
    if not renderer or not tostring(renderer._type):find('renderer_2d',1,true) then
        return nil,'The Actions renderer requires SDL 2D.'
    end
    return file
end

function aw_path()
    local ok,file,why=pcall(resolve)
    if not ok then return nil,'AnvilWeave renderer check failed: '..tostring(file) end
    return file,why
end

function supported()
    local file,why=aw_path()
    return file~=nil,why
end

-- Never try an old copy left by an overlay install.
function path()
    return aw_path()
end

local function command(...)
    local output,code=dfhack.run_command_silent(...)
    assert(code==0,output)
    return output
end

-- Both movement modes use AW's host adapter. Missing fields must never be
-- guessed as "off", especially when restoring the player's original options.
function readMovement()
    local base,why=reqscript('anvilweave').smoothMovement()
    assert(type(base)=='table' and type(base.enabled)=='boolean' and
        type(base.flip)=='boolean' and type(base.zlevel)=='boolean',
        why or 'Incomplete smooth-movement status from AnvilWeave.')
    return base
end

function stop()
    state.active=false
    state.sample=nil
    if state.native and state.owns then
        assert(state.native.release_hooks())
        state.native.clear()
        state.owns=nil
    end
    if state.previous then
        local current=readMovement()
        if current.enabled then command('disable','smooth-movement') end
        -- Enabling the plugin can reset both flags. Retain the snapshot
        -- until all writes succeed so cleanup can be retried.
        for _,key in ipairs{'flip','zlevel'} do
            command('smooth-movement',key,state.previous[key] and 'on' or 'off')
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
    local file
    if not state.active then file=assert(aw_path()) end
    if not state.native then
        local open,err=package.loadlib(file,'luaopen_dwarf_actions_renderer')
        assert(open,err)
        local n=open()
        assert(type(n)=='table' and n.version==NATIVE_ABI,'Actions renderer ABI mismatch. Restart after updating.')
        assert(n.release_hooks and n.work_snapshot_version==1 and n.lower_steps and
            n.combat_hit_pose and n.combat_attack_variants and n.combat_spear_fx and n.combat_facing
            and n.combat_dodge_passthrough and n.vanilla_work_fx and n.work_flash_fx,
            'Incompatible Actions renderer. Restart after updating.')
        state.native,state.path=n,file
    end
    return state.native
end

function start(tick)
    if state.active then return state end
    local ok,why=pcall(function()
        local n=native()
        if state.previous then stop() end
        local base=readMovement()
        if not base.enabled then
            state.previous=base
            command('enable','smooth-movement')
        end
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
