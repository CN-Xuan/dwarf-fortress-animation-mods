--@ module = true
local overlay=require('plugins.overlay')
local json=require('json')
local eventful=require('plugins.eventful')
local combat=reqscript('internal/dwarf-actions/combat')
local sites=reqscript('internal/dwarf-actions/workshops')
local speed=reqscript('internal/dwarf-actions/speed')
local walk_mode=reqscript('internal/dwarf-actions/walk-mode')
local NAME='dwarf-actions.whole'
local VERSION='0.6.8'
local CONFIG=dfhack.getConfigPath()..'/dwarf-actions.json'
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
runtime=runtime or {version=VERSION,enabled=enabled,combat={},recent_combat={},hits={},dodges={},workers={}}
function reset()
    if runtime.bridge then runtime.bridge.work_snapshot('') end
    runtime.combat={}
    runtime.recent_combat={}
    runtime.hits={}
    runtime.dodges={}
    runtime.workers={}
    runtime.tick=nil
    runtime.last_publish=nil
    runtime.retry_renderer_at=nil
end
function stop()
    reset()
    eventful.onUnitAttack['dwarf-actions']=nil
    eventful.onReport['dwarf-actions']=nil
    runtime.bridge=nil
    runtime.walking_generation=nil
    runtime.waiting=nil
    walk_mode.stop()
end
local function same_position(a,b)
    return a.x==b.x and a.y==b.y and a.z==b.z
end
local function eligible_attacker(unit)
    local f=unit.flags1
    return not (f.on_ground or f.caged or f.projectile or f.rider or f.ridden or unit.flags2.swimming)
        and dfhack.units.isActive(unit) and not dfhack.units.isDead(unit)
end
local function tile_visible(pos)
    local block=dfhack.maps.getTileBlock(pos)
    return block and not block.designation[pos.x%16][pos.y%16].hidden
end
local function queue_reaction(attack,defender,tick,miss)
    if not defender or not dfhack.units.isActive(defender) or dfhack.units.isDead(defender)
        or defender.flags1.on_ground or defender.flags1.caged or defender.flags1.projectile
        or defender.flags1.rider or defender.flags1.ridden or defender.flags2.swimming
        or combat.dodging(defender) or (runtime.dodges[defender.id] or -math.huge)>tick then return end
    local previous=runtime.hits[defender.id]
    if miss and previous and not previous.miss and combat.hit_pose(previous,tick) then return end
    local hit=combat.reaction(attack,defender.pos,tick,miss)
    if not hit then return end
    runtime.hits[defender.id]=hit
    if miss then runtime.misses_confirmed=(runtime.misses_confirmed or 0)+1
    else runtime.hits_confirmed=(runtime.hits_confirmed or 0)+1 end
end
local function on_wound(attacker_id,defender_id,wound_id)
    local attack=runtime.combat[attacker_id]
    if not attack or attack.target~=defender_id or wound_id<0 then return end
    attack.outcome='hit'
    queue_reaction(attack,df.unit.find(defender_id),df.global.cur_year*403200+df.global.cur_year_tick,false)
end
local function has_report(unit,report_id)
    for _,category in ipairs{df.unit_report_type.Combat,df.unit_report_type.Sparring,df.unit_report_type.Hunting} do
        local ids=unit.reports.log[category]
        for i=#ids-1,math.max(0,#ids-24),-1 do
            if ids[i]==report_id then return true end
        end
    end
    return false
end
local function on_combat_report(report_id)
    if next(runtime.combat)==nil and next(runtime.recent_combat)==nil then return end
    local report=df.report.find(report_id)
    if not report or report.flags.continuation then return end
    local tick=df.global.cur_year*403200+df.global.cur_year_tick
    local report_tick=report.year*403200+report.time
    if math.abs(tick-report_tick)>6 then return end
    local outcome=combat.report_outcome(report)
    if not outcome then return end
    local matched,defender
    for _,attacks in ipairs{runtime.combat,runtime.recent_combat} do
        for _,attack in pairs(attacks) do
            local contact=attack.strike_at or attack.recover_at
            if contact and math.abs(report_tick-contact)<=5 then
                local source,target=df.unit.find(attack.id),df.unit.find(attack.target)
                if source and target and has_report(source,report_id) and has_report(target,report_id) then
                    if matched then return end  -- The report does not identify which tracked attack resolved.
                    matched,defender=attack,target
                end
            end
        end
    end
    if not matched then return end
    if outcome=='miss' then
        if matched.outcome then return end
        if defender.pos.x~=matched.target_x or defender.pos.y~=matched.target_y then return end
        matched.outcome='miss'
        queue_reaction(matched,defender,tick,true)
    else
        matched.outcome=outcome
        local hit=runtime.hits[defender.id]
        if hit and hit.miss then runtime.hits[defender.id]=nil end
        if outcome=='dodge' then runtime.dodges[defender.id]=tick+14 end
    end
end
local work_styles={
    mine={token='p',period=44,lift=14,contact=23,hold=3,back=4200,lean=11300},
    chop={token='x',vanilla=true,period=49,lift=17,contact=26,hold=4,back=5800,lean=11800},
    construction={token='m',period=30,lift=8,contact=14,hold=2,back=2200,lean=7900},
    demolition={token='s',vanilla=true,period=46,lift=13,contact=22,hold=5,back=5400,lean=12000},
    workshop={token='c',period=27,lift=8,contact=14,hold=2,back=1400,lean=5500},
}

local function work_target(job,p)
    if job.job_type==df.job_type.Dig or job.job_type==df.job_type.FellTree then
        local target=job.pos
        if p.z~=target.z or math.abs(target.x-p.x)>1 or math.abs(target.y-p.y)>1
            or same_position(p,target) then return end
        return job.job_type==df.job_type.Dig and 'mine' or 'chop',target
    end
    if not runtime.bridge.work_tool_fx then return end
    local site=sites.get_construction_site(job,p)
    local kind='construction'
    if not site then site=sites.get_demolition_site(job,p);kind='demolition' end
    if not site then site=sites.get_site(job,p);kind='workshop' end
    if not site then return end
    if not site.x1 then return kind,job.pos end
    return kind,{x=(site.x1+site.x2)//2,y=(site.y1+site.y2)//2}
end

local function sample_worker(unit,previous,tick)
    local job=unit.job.current_job
    if not job or (not runtime.bridge.work_tool_fx and job.job_type~=df.job_type.Dig) then return end
    local p=unit.pos
    local kind,target=work_target(job,p)
    if not kind or not eligible_attacker(unit) or not tile_visible(p) or not dfhack.units.isCitizen(unit)
        or unit.counters.unconscious~=0 then return end
    local working=false
    local types=df.unit_action_type
    for _,action in ipairs(unit.actions) do
        if action.type==types.Move or action.type==types.Attack then return end
        if action.type==types.Job or action.type==types.JobRecover then working=true end
    end
    local direction=combat.target_direction(p,target)
    -- Workers can stand directly on a workbench or a one-tile building.
    if direction==0 then direction=1 end
    if previous and previous.kind==kind and previous.job==job.id and previous.direction==direction
        and same_position(p,previous) and tick>=previous.last_work then
        -- DF can briefly clear the action slot between successive work ticks.
        if working then previous.last_work=tick end
        if tick-previous.last_work<=6 then return previous end
    end
    if working then
        return {kind=kind,job=job.id,start=tick,last_work=tick,x=p.x,y=p.y,z=p.z,direction=direction}
    end
end

local function smooth(t)
    t=math.max(0,math.min(1,t))
    return t*t*(3-2*t)
end

local function work_pose(worker,tick)
    -- A slower lift, quick downswing and brief hold before the body relaxes.
    local style=work_styles[worker.kind]
    local age=(tick-worker.start)%style.period
    local release=style.contact+style.hold
    local lift=smooth(age/style.lift)
    local swing=smooth((age-style.lift)/(style.contact-style.lift))
    local recover=smooth((age-release)/(style.period-release))
    local travel=.32*(1-lift)+swing-.68*recover
    local lean=style.back*(swing-lift)+style.lean*(swing-recover)
    if worker.direction<0 then lean=-lean end
    local mine=worker.kind=='mine'
    local vanilla=mine and runtime.mining~='ghost' and runtime.bridge.vanilla_pick_fx
    if vanilla or (not mine and runtime.work~='ghost' and runtime.bridge.work_flash_fx) then
        local frame_ticks=style.period>=40 and 4 or 3
        local frame=(age-style.contact+2)//frame_ticks
        if frame<0 or frame>3 then return lean,0 end
        if vanilla then return lean,185,'v',frame end
        local token=style.token:upper()
        local mode=runtime.work or 'auto'
        if runtime.bridge.vanilla_work_fx and (mode=='vanilla' or (mode=='auto' and style.vanilla)) then
            token='V'..token
        end
        return lean,255,token,frame
    end
    local alpha=185*smooth((age+1)/math.min(8,style.lift))*(1-recover)
    return lean,math.max(1,alpha),style.token,travel*1000
end

local function capture(tick,vp,wx,wy,wz)
    local fighting,workers={},{}
    for _,u in ipairs(df.global.world.units.active) do
        local p=u.pos
        if p.z~=wz or p.x<=wx or p.y<=wy or p.x>=wx+vp.dim_x-1 or p.y>=wy+vp.dim_y-1 then goto continue end
        if combat.dodging(u) then runtime.dodges[u.id]=tick+14 end
        if runtime.dodges[u.id] and tick<runtime.dodges[u.id] then goto continue end
        local attack=combat.sample(u,runtime.combat[u.id],tick)
        if attack then
            if eligible_attacker(u) and tile_visible(p) then fighting[u.id]=attack end
        elseif runtime.bridge.mining_pick_fx then
            workers[u.id]=sample_worker(u,runtime.workers[u.id],tick)
        end
        ::continue::
    end
    -- A new attack may replace the current action before eventful delivers the old report.
    for id,old in pairs(runtime.combat) do
        local contact=old.strike_at or old.recover_at
        if contact and math.abs(tick-contact)<=5 and (not fighting[id] or fighting[id].action~=old.action) then
            runtime.recent_combat[id]=old
        end
    end
    for id,old in pairs(runtime.recent_combat) do
        local contact=old.strike_at or old.recover_at
        if tick-contact>12 or fighting[id] and fighting[id].action==old.action then runtime.recent_combat[id]=nil end
    end
    runtime.combat=fighting
    runtime.workers=workers
    runtime.tick=tick
end
local function draw()
    if not dfhack.isMapLoaded() or not dfhack.world.isFortressMode() then return end
    if not runtime.enabled then return end
    local tick=df.global.cur_year*403200+df.global.cur_year_tick
    if runtime.retry_renderer_at and dfhack.getTickCount()<runtime.retry_renderer_at then return end
    local n,generation=walk_mode.acquire(tick)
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
    runtime.renderer_mode=generation and 'shared' or 'standalone'
    if not eventful.onUnitAttack['dwarf-actions'] then
        eventful.onUnitAttack['dwarf-actions']=on_wound
        eventful.enableEvent(eventful.eventType.UNIT_ATTACK,1)
        eventful.onReport['dwarf-actions']=on_combat_report
        eventful.enableEvent(eventful.eventType.REPORT,1)
    end
    local rows={}
    local wx,wy,wz=df.global.window_x,df.global.window_y,df.global.window_z
    local vp=df.global.gps.main_viewport
    if vp then
        local view=('%d %d %d %d %d'):format(wx,wy,wz,vp.dim_x,vp.dim_y)
        if runtime.tick~=tick or runtime.sampled_view~=view then
            capture(tick,vp,wx,wy,wz)
            runtime.sampled_view=view
        end
    end
    local reacting={}
    for id,until_tick in pairs(runtime.dodges) do
        local unit=df.unit.find(id)
        if not unit or tick>=until_tick then
            runtime.dodges[id]=nil
        else
            local p=unit.pos
            local x,y=p.x-wx,p.y-wy
            if vp and p.z==wz and x>0 and y>0 and x<vp.dim_x-1 and y<vp.dim_y-1 then
                if n.combat_dodge_passthrough then rows[#rows+1]=('%d %d %d 0 d\n'):format(id,x,y) end
                reacting[id]=true
            end
        end
    end
    for id,hit in pairs(runtime.hits) do
        local angle,dx,dy,tint=combat.hit_pose(hit,tick)
        if not angle then
            runtime.hits[id]=nil
        elseif vp and hit.z==wz and not reacting[id] then
            local x,y=hit.x-wx,hit.y-wy
            local attack=runtime.combat[id]
            local unit=df.unit.find(id)
            if x>0 and y>0 and x<vp.dim_x-1 and y<vp.dim_y-1 and unit
                and same_position(unit.pos,hit) and not dfhack.units.isDead(unit) and not unit.flags1.on_ground
                and tile_visible(unit.pos) and not (attack and combat.effect(attack,n)>0) then
                if n.combat_hit_pose then
                    rows[#rows+1]=('%d %d %d %.0f h %.0f %.0f %.0f\n'):format(id,x,y,angle,dx,dy,tint)
                    reacting[id]=true
                elseif dfhack.units.isCitizen(unit) and math.abs(angle)>10 then
                    -- Older Walking renderers can still show a lateral recoil.
                    rows[#rows+1]=('%d %d %d %.0f\n'):format(id,x,y,angle)
                    reacting[id]=true
                end
            end
        end
    end
    if vp then
        for id,worker in pairs(runtime.workers) do
            if not reacting[id] then
                local angle,alpha,token,travel=work_pose(worker,tick)
                local row=('%d %d %d %.0f a %d %.0f'):format(
                    id,worker.x-wx,worker.y-wy,angle,worker.direction,alpha)
                if token then row=row..(' %s %.0f'):format(token,travel) end
                rows[#rows+1]=row..'\n'
            end
        end
        for id,a in pairs(runtime.combat) do
            local unit=df.unit.find(id)
            if not reacting[id] and unit and same_position(unit.pos,a) then
                local x,y=a.x-wx,a.y-wy
                local angle=combat.attack_angle(a)
                local alpha,travel=combat.effect(a,n)
                if a.kind=='thrust' and alpha>0 then
                    rows[#rows+1]=('%d %d %d %.0f a %d %d t %d\n'):format(id,x,y,angle,a.direction,alpha,travel)
                elseif alpha>0 and n.combat_attack_variants and (a.kind=='impact' or a.kind=='lash') then
                    local token=a.kind=='impact' and 'b' or 'l'
                    rows[#rows+1]=('%d %d %d %.0f a %d %d %s\n'):format(id,x,y,angle,a.direction,alpha,token)
                elseif n.combat_facing or alpha>0 then
                    rows[#rows+1]=('%d %d %d %.0f a %d %d\n'):format(id,x,y,angle,a.direction,alpha)
                elseif math.abs(angle)>10 then
                    rows[#rows+1]=('%d %d %d %.0f\n'):format(id,x,y,angle)
                end
            end
        end
    end
    local data,now=table.concat(rows),dfhack.getTickCount()
    local last=runtime.last_publish
    if last and last.data==data and last.x==wx and last.y==wy and last.z==wz and now>=last.time
        and (#data==0 or now-last.time<150) then return end
    assert(n.work_snapshot(data,wx,wy,wz),'Invalid combat renderer snapshot')
    runtime.last_publish={data=data,x=wx,y=wy,z=wz,time=now}
    runtime.publishes=(runtime.publishes or 0)+1
end
Whole=defclass(Whole,overlay.OverlayWidget)
Whole.ATTRS{desc='Dwarf combat and work animations.',viewscreens='dwarfmode',default_enabled=true}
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
elseif args[1]=='mining' and (args[2]=='vanilla' or args[2]=='ghost') then
    runtime.mining=args[2]
    print('Dwarf Actions mining '..runtime.mining)
elseif args[1]=='work' and (args[2]=='auto' or args[2]=='vanilla' or args[2]=='flash' or args[2]=='ghost') then
    runtime.work=args[2]
    print('Dwarf Actions work '..runtime.work)
elseif not args[1] or args[1]=='status' then
    local attackers=0
    for _ in pairs(runtime.combat) do attackers=attackers+1 end
    print(json.encode{version=VERSION,enabled=runtime.enabled,combat_attackers=attackers,
        publishes=runtime.publishes,renderer=runtime.bridge and runtime.renderer_mode or nil,
        walk_mode=walk_mode.current(),waiting=runtime.waiting,error=runtime.error,
        mining=runtime.mining or 'vanilla',work=runtime.work or 'auto',combat_hits=runtime.hits_confirmed,
        combat_misses=runtime.misses_confirmed,
        native=runtime.bridge and runtime.bridge.work_status() or nil})
else print('dwarf-actions on | off | status | mining ghost | mining vanilla | work auto | work vanilla | work flash | work ghost') end
