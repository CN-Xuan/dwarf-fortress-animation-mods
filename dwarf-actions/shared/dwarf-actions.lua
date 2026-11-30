--@ module = true
local overlay=require('plugins.overlay')
local json=require('json')
local core=reqscript('internal/dwarf-actions/state')
local motion=reqscript('internal/dwarf-actions/motion')
local workshops=reqscript('internal/dwarf-actions/workshops')
local swings=reqscript('internal/dwarf-actions/swings')
local speed=reqscript('internal/dwarf-actions/speed')
local walk_mode=reqscript('internal/dwarf-actions/walk-mode')
local NAME='dwarf-actions.whole'
local VERSION='0.6.4'
local CONFIG=dfhack.getConfigPath()..'/dwarf-actions.json'
local kinds={Dig='mine',FellTree='chop'}
local site_checks={workshop=workshops.get_site,construction=workshops.get_construction_site,demolition=workshops.get_demolition_site}
if runtime and runtime.version~=VERSION then
    if reset then pcall(reset) end
    if stop then pcall(stop) end
    dfhack.onStateChange['dwarf-actions']=nil
    runtime=nil
end
local enabled=true
if dfhack.filesystem.exists(CONFIG) then
    local ok,p=pcall(json.decode_file,CONFIG)
    if ok and type(p)=='table' and type(p.enabled)=='boolean' then enabled=p.enabled end
end
runtime=runtime or {version=VERSION,enabled=enabled,state=core.new(),snapshot={},idle={},swing=swings.new(),
    swing_candidates={},swing_poses={}}
function reset()
    if runtime.bridge then runtime.bridge.work_snapshot('') end
    swings.stop(runtime.swing)
    runtime.swing=swings.new()
    runtime.swing_candidates={}
    runtime.swing_poses={}
    runtime.state=core.new()
    runtime.snapshot={}
    runtime.idle={}
    runtime.tick=nil
    runtime.last_publish=nil
    runtime.retry_renderer_at=nil
end
function stop()
    reset()
    runtime.bridge=nil
    runtime.walking_generation=nil
    runtime.waiting=nil
    walk_mode.stop()
end
local function work_activity(unit)
    local working=false
    for _,action in ipairs(unit.actions) do
        if action.type==df.unit_action_type.Move then return false,true end
        if action.type==df.unit_action_type.Job or action.type==df.unit_action_type.JobRecover then working=true end
    end
    return working,false
end
local function same_position(a,b)
    return a.x==b.x and a.y==b.y and a.z==b.z
end
local function eligible_dwarf(unit)
    local flags=unit.flags1
    return not flags.caged and not flags.on_ground
        and dfhack.units.isActive(unit) and dfhack.units.isCitizen(unit) and not dfhack.units.isDead(unit)
        and df.global.world.raws.creatures.all[unit.race].creature_id=='DWARF'
end
local function idle_posture(unit)
    local flags=unit.flags1
    if unit.job.current_job or flags.on_ground or flags.caged or flags.projectile
        or flags.rider or flags.ridden or unit.flags2.swimming or unit.counters.unconscious~=0 then
        return false
    end
    -- DF keeps unused action slots in the vector after a unit stops.
    for _,action in ipairs(unit.actions) do
        if action.type~=df.unit_action_type.None then return false end
    end
    return true
end
local function tile_visible(pos)
    local block=dfhack.maps.getTileBlock(pos)
    return block and not block.designation[pos.x%16][pos.y%16].hidden
end
local function capture(tick,vp,wx,wy,wz)
    local samples,idle,candidates={},{},{}
    local previous_idle=tick>= (runtime.tick or tick) and runtime.idle or {}
    for _,u in ipairs(df.global.world.units.active) do
        local p=u.pos
        if p.z~=wz or p.x<=wx or p.y<=wy or p.x>=wx+vp.dim_x-1 or p.y>=wy+vp.dim_y-1 then goto continue end
        local job=u.job.current_job
        if not job then
            if idle_posture(u) and eligible_dwarf(u) and tile_visible(p) then
                local previous=previous_idle[u.id]
                idle[u.id]=previous and same_position(p,previous) and previous or {x=p.x,y=p.y,z=p.z,since=tick}
            end
            goto continue
        end
        local kind=kinds[df.job_type[job.job_type]]
        local site
        if not kind then
            for _,name in ipairs{'workshop','construction','demolition'} do
                site=site_checks[name](job,p)
                if site then kind=name;break end
            end
        end
        if kind then
            local eligible=eligible_dwarf(u)
            local working,moving=work_activity(u)
            local tool
            if kind=='mine' or kind=='chop' then
                local skill=kind=='mine' and df.job_skill.MINING or df.job_skill.AXE
                for _,item in ipairs(u.inventory) do
                    if item.mode==1 and item.item:getMeleeSkill()==skill then tool=item.item.id;break end
                end
            end
            local visible=tile_visible(p)
            if eligible and visible and tool then
                local active=working and not moving and p.z==job.pos.z and
                    math.abs(p.x-job.pos.x)<=1 and math.abs(p.y-job.pos.y)<=1
                candidates[#candidates+1]={id=u.id,kind=kind,tool=tool,active=active}
            end
            samples[#samples+1]={id=u.id,job_id=job.id,kind=kind,pos={x=p.x,y=p.y,z=p.z},
                target=site and {x=p.x,y=p.y,z=p.z} or {x=job.pos.x,y=job.pos.y,z=job.pos.z},eligible=eligible,
                visible=visible,
                working=working,moving=moving,tool_id=tool,worksite_id=site and site.id}
        end
        ::continue::
    end
    runtime.idle=idle
    runtime.swing_candidates=candidates
    runtime.snapshot=core.update(runtime.state,samples,tick,motion.periods,4);runtime.tick=tick
end
local function draw()
    if not dfhack.isMapLoaded() or not dfhack.world.isFortressMode() then return end
    if not runtime.enabled then return end
    local tick=df.global.cur_year*403200+df.global.cur_year_tick
    if runtime.retry_renderer_at and dfhack.getTickCount()<runtime.retry_renderer_at then return end
    local n,generation,standalone=walk_mode.acquire(tick)
    if not n then
        if runtime.bridge then reset();runtime.bridge=nil end
        runtime.waiting=generation
        runtime.retry_renderer_at=dfhack.getTickCount()+1000
        return
    end
    if runtime.bridge~=n or runtime.walking_generation~=generation then reset() end
    runtime.bridge=n
    runtime.walking_generation=generation
    runtime.waiting=nil
    runtime.renderer_mode=standalone and 'standalone' or 'shared'
    local rows,swing_poses={},{}
    local wx,wy,wz=df.global.window_x,df.global.window_y,df.global.window_z
    local vp=df.global.gps.main_viewport
    if vp then
        local view=('%d %d %d %d %d'):format(wx,wy,wz,vp.dim_x,vp.dim_y)
        if runtime.tick~=tick or runtime.sampled_view~=view then
            capture(tick,vp,wx,wy,wz)
            runtime.sampled_view=view
        end
    end
    swings.update(runtime.swing,n,runtime.swing_candidates,
        standalone and standalone.walk_candidates,standalone and standalone.walk_warmup)
    for _,a in ipairs(runtime.snapshot) do
        local u=df.unit.find(a.id)
        local check_site=site_checks[a.kind]
        local site=check_site and u and check_site(u.job.current_job,u.pos)
        local x,y=a.pos.x-wx,a.pos.y-wy
        if vp and a.pos.z==wz and x>0 and y>0 and x<vp.dim_x-1 and y<vp.dim_y-1
            and u and u.job.current_job and u.job.current_job.id==a.job_id
            and (not check_site or site and site.id==a.worksite_id)
            and u.pos.x==a.pos.x and u.pos.y==a.pos.y and u.pos.z==a.pos.z then
            local working,moving=work_activity(u)
            if moving or not (working or a.rest) then goto next_pose end
            if a.kind=='mine' or a.kind=='chop' then
                local atlas=swings.matching_atlas(runtime.swing,u,a.tool_id)
                if atlas then
                    local pose=motion.work_swing(runtime.swing_poses[a.id],a,tick,atlas)
                    swing_poses[a.id]=pose
                    rows[#rows+1]=('%d %d %d 0 s %d %d %d %d\n'):format(
                        a.id,x,y,atlas,pose.frame,pose.facing,pose.direction)
                end
            else
                local angle=motion.angle(a.kind,a.phase,a.facing)
                rows[#rows+1]=('%d %d %d %.0f\n'):format(a.id,x,y,angle*1000)
            end
        end
        ::next_pose::
    end
    if vp then
        for id,actor in pairs(runtime.idle) do
            local x,y=actor.x-wx,actor.y-wy
            if actor.z==wz and x>0 and y>0 and x<vp.dim_x-1 and y<vp.dim_y-1 then
                local unit=df.unit.find(id)
                if unit and same_position(unit.pos,actor) and idle_posture(unit) then
                    local expansion=motion.breathing(tick,id,actor.since)
                    if expansion>0 then rows[#rows+1]=('%d %d %d 0 %d\n'):format(id,x,y,expansion) end
                end
            end
        end
    end
    runtime.swing_poses=swing_poses
    local data,now=table.concat(rows),dfhack.getTickCount()
    local last=runtime.last_publish
    if last and last.data==data and last.x==wx and last.y==wy and last.z==wz and now>=last.time
        and (#data==0 or now-last.time<150) then return end
    assert(n.work_snapshot(data,wx,wy,wz),'Invalid work renderer snapshot')
    runtime.last_publish={data=data,x=wx,y=wy,z=wz,time=now}
    runtime.publishes=(runtime.publishes or 0)+1
end
Whole=defclass(Whole,overlay.OverlayWidget)
Whole.ATTRS{desc='Dwarf walking, work motions and idle breathing.',viewscreens='dwarfmode',default_enabled=true}
function Whole:onRenderFrame()
    local ok,err=pcall(draw)
    if not ok then
        runtime.enabled=false
        local stopped,why=pcall(stop)
        runtime.error=tostring(err)..(stopped and '' or ('; '..tostring(why)))
        dfhack.printerr('dwarf-actions: '..runtime.error)
    end
end
function Whole.overlay_ondisable()stop()end
local function switch_walk()
    if not runtime.enabled or not overlay.isOverlayEnabled(NAME) then return end
    reset()
    runtime.bridge=nil
    runtime.walking_generation=nil
    local ok, changed, why=pcall(walk_mode.switch,df.global.cur_year*403200+df.global.cur_year_tick)
    if ok and changed then
        df.global.gps.force_full_display_count=1
    else
        dfhack.printerr('Dwarf Actions: '..tostring(ok and why or changed))
    end
end
Controls=defclass(Controls,speed.Speed)
function Controls:walk_mode()
    return walk_mode.current(), runtime.enabled and overlay.isOverlayEnabled(NAME) and walk_mode.can_switch()
end
function Controls:switch_walk() switch_walk() end
OVERLAY_WIDGETS={whole=Whole,speed=Controls}
dfhack.onStateChange['dwarf-actions-whole']=function(code)
    if code==SC_MAP_UNLOADED or code==SC_WORLD_UNLOADED or code==SC_MAP_LOADED then stop() end
end
if dfhack_flags.module then return end
local args={...}
if args[1]=='on' or args[1]=='off' then
    stop();runtime.enabled=args[1]=='on';runtime.error=nil
    json.encode_file({enabled=runtime.enabled},CONFIG)
    if runtime.enabled then
        if not overlay.get_state().db[NAME] then overlay.rescan() end
        local text,code=dfhack.run_command_silent('overlay','enable',NAME);assert(code==0,text)
    end
    print('Dwarf Actions '..args[1])
elseif not args[1] or args[1]=='status' then
    local counts={mine=0,chop=0,workshop=0,construction=0,demolition=0}
    for _,a in ipairs(runtime.snapshot) do counts[a.kind]=counts[a.kind]+1 end
    print(json.encode{version=VERSION,enabled=runtime.enabled,actors=#runtime.snapshot,actor_kinds=counts,mining_hits=motion.mining_hits,mining_period_ticks=motion.periods.mine,
        publishes=runtime.publishes,renderer=runtime.bridge and runtime.renderer_mode or nil,walk_mode=walk_mode.current(),waiting=runtime.waiting,error=runtime.error,
        swing_appearances=runtime.swing.captured,swing_capture_error=runtime.swing.last_error,
        native=runtime.bridge and runtime.bridge.work_status() or nil})
else print('dwarf-actions on | off | status') end
