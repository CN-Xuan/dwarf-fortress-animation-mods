--@ module = true
-- Owns the standalone Actions renderer and its DFHack smooth-movement session.
local dll='/internal/dwarf-actions/dwarf-actions-renderer.dll'
local motion=reqscript('internal/dwarf-actions/motion')
local state={active=false,positions={},walk_candidates={},walk_warmup={}}
local max_step_ms=900

local function path()
    local script=dfhack.findScript('dwarf-actions')
    local directory=script and script:gsub('\\','/'):match('^(.*)/')
    return directory and directory..dll
end

local function command(...)
    local output,code=dfhack.run_command_silent(...)
    assert(code==0,output)
    return output
end

local function base_status()
    local status=command('smooth-movement')
    return {
        enabled=status:find('smooth-movement: enabled',1,true)~=nil,
        flip=status:find('sprite flipping: on',1,true)~=nil,
        lower=status:find('lower z-level animation: on',1,true)~=nil,
    }
end

function stop()
    state.active=false
    state.sample=nil
    state.positions={}
    state.walk_candidates={}
    state.walk_warmup={}
    if state.native and state.owns then
        assert(state.native.release_hooks())
        state.native.clear()
        state.owns=nil
    end
    local previous=state.previous
    if previous then
        local current=base_status()
        if current.enabled~=previous.enabled then
            command(previous.enabled and 'enable' or 'disable','smooth-movement')
        end
        current=base_status()
        if current.flip~=previous.flip then command('smooth-movement','flip',previous.flip and 'on' or 'off') end
        if current.lower~=previous.lower then command('smooth-movement','zlevel',previous.lower and 'on' or 'off') end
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

    local units,occupancy,positions,walk,warmup={},{},{},{},{}
    local raws=df.global.world.raws.creatures.all
    for _,u in ipairs(df.global.world.units.active) do
        local p=u.pos
        local x,y=p.x-wx,p.y-wy
        if p.z==wz and x>=-4 and y>=-4 and x<w+4 and y<h+4 and dfhack.units.isActive(u) then
            occupancy[#occupancy+1]=('%d %d %d 1\n'):format(u.id,x,y)
            local flags=u.flags1
            if raws[u.race].creature_id=='DWARF' and dfhack.units.isCitizen(u)
                and not (flags.on_ground or flags.caged or flags.projectile or flags.rider or flags.ridden
                    or u.flags2.swimming or dfhack.units.isDead(u)) then
                local prior=state.positions[u.id]
                local side=1
                local last_step,duration,held=0,0,0
                if prior and prior.z==p.z and math.abs(prior.x-p.x)<=1 and math.abs(prior.y-p.y)<=1 then
                    side=prior.side
                    if not paused then last_step,duration,held=prior.last_step,prior.duration,prior.held end
                    if not paused and (prior.x~=p.x or prior.y~=p.y) then
                        local interval=now-last_step
                        if last_step>0 and interval>0 and interval<=max_step_ms then
                            local slack=math.min(50,math.floor(interval*.12))
                            duration=math.min(max_step_ms,math.max(44,interval+slack))
                        else
                            duration=180
                        end
                        side,last_step=-side,now
                        held=motion.walk_held_arms(u)
                    end
                end
                positions[u.id]={x=p.x,y=p.y,z=p.z,side=side,last_step=last_step,duration=duration,held=held}
                local age=now-last_step
                -- A confirmed walker can start another tile before the display
                -- reaches the previous one. Keep its limbs on that moving sprite.
                local recent_step=last_step>0 and age>=0 and age<math.max(duration,200)
                local row=('%d %d %d %d %d'):format(u.id,x,y,side,recent_step and 1 or 0)
                if recent_step and age<duration then row=row..(' w %d %d %d'):format(age,duration,held) end
                units[#units+1]=row..'\n'
                if x>=1 and y>=1 and x<w-1 and y<h-1 and u.texpos[1][0]>0 then
                    local moving=last_step>0 and now-last_step<=650
                    if not moving then
                        for _,action in ipairs(u.actions) do
                            if action.type==df.unit_action_type.Move then moving=true;break end
                        end
                    end
                    local candidates=moving and walk or warmup
                    candidates[#candidates+1]=u.id
                end
            end
        end
    end
    assert(state.native.snapshot(table.concat(units),address,slot,table.concat(occupancy),wx,wy,wz))
    state.positions=positions
    state.walk_candidates=walk
    state.walk_warmup=warmup
    state.sample={tick=tick,time=now,x=wx,y=wy,z=wz,vp=address,w=w,h=h,paused=paused}
end

function start(tick)
    if state.active then return state end
    local ok,why=pcall(function()
        local version=dfhack.getDFVersion()
        assert((version=='v0.53.17 win64 STEAM' or version=='53.17') and dfhack.getDFHackVersion()=='53.17-r1',
            'Standalone Actions requires Windows DF 53.17 and DFHack 53.17-r1')
        local renderer=df.global.enabler and df.global.enabler.renderer
        assert(renderer and tostring(renderer._type):find('renderer_2d',1,true),'Standalone Actions requires the SDL 2D renderer')
        if not state.native then
            local open,err=package.loadlib(assert(path(),'Actions renderer path missing'),'luaopen_dwarf_actions_renderer')
            assert(open,err)
            state.native=open()
        end
        local n=state.native
        assert(n and n.release_hooks and n.work_snapshot_version==1 and n.targeted_directions==8 and n.work_facing and
            n.swing_atlas and n.idle_breathing==2 and n.walk_atlas and n.walk_cadence and n.walk_torso,
            'Incompatible Actions renderer')
        if state.previous then stop() end
        state.previous=base_status()
        if not state.previous.enabled then command('enable','smooth-movement') end
        assert(n.install())
        state.owns=true
        command('smooth-movement','flip','on')
        command('smooth-movement','zlevel','off')
        assert(n.set_angle(0))
        -- Status icons share the designation layer with map orders. Register
        -- their exact textures so only unit-owned icons inherit movement.
        local function status_tiles(setter,first,last)
            local tiles,seen={},{}
            for row=first,last do
                local ok,color,gray=pcall(dfhack.screen.findGraphicsTile,'UNIT_STATUS',0,row)
                if ok then for _,tile in pairs{color,gray}do
                    if type(tile)=='number' and tile>0 and tile%1==0 and not seen[tile]then
                        tiles[#tiles+1]=tile;seen[tile]=true
                    end
                end end
            end
            assert(setter(table.unpack(tiles)))
        end
        status_tiles(n.set_head_status_tiles,0,36)
        status_tiles(n.set_foot_status_tiles,37,40)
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
