--@ module = true
local overlay=require('plugins.overlay')
local json=require('json')
-- Damage and report notifications are optional. Missing eventful must not
-- prevent the toolbar from loading or the speed cap from being restored.
local events_ok,eventful=pcall(function()
    local plugin=require('plugins.eventful')
    if plugin.onUnitAttack and plugin.onReport and type(plugin.enableEvent)=='function'
            and plugin.eventType.UNIT_ATTACK and plugin.eventType.REPORT then
        return plugin
    end
end)
if not events_ok then eventful=nil end
local combat=reqscript('internal/dwarf-actions/combat')
local sites=reqscript('internal/dwarf-actions/workshops')
local activity=reqscript('internal/dwarf-actions/activity')
local speed=reqscript('internal/dwarf-actions/speed')
local walk_mode=reqscript('internal/dwarf-actions/walk-mode')
local NAME='dwarf-actions.whole'
local VERSION='0.8.3'
local CONFIG=dfhack.getConfigPath()..'/dwarf-actions.json'
if runtime and runtime.version~=VERSION then
    if reset then pcall(reset) end
    if stop then pcall(stop) end
    dfhack.onStateChange['dwarf-actions']=nil
    runtime=nil
end
walk_mode.initialize(VERSION)
local settings={enabled=true,walk=true,work=true,combat=true,talk=false}
if dfhack.filesystem.exists(CONFIG) then
    local ok,p=pcall(json.decode_file,CONFIG)
    if ok and type(p)=='table' then
        for k in pairs(settings) do
            if type(p[k])=='boolean' then settings[k]=p[k] end
        end
    end
end
runtime=runtime or {version=VERSION,settings=settings,enabled=settings.enabled,
    combat={},recent_combat={},hits={},dodges={},workers={},meals={}}
settings=runtime.settings
local function save_setting(key,value)
    local old=settings[key]
    settings[key]=value
    local ok,err=pcall(json.encode_file,settings,CONFIG)
    if not ok then settings[key]=old;error(err) end
end
local function clear_events()
    if not eventful then return end
    eventful.onUnitAttack['dwarf-actions']=nil
    eventful.onReport['dwarf-actions']=nil
end
function reset()
    if runtime.bridge then runtime.bridge.work_snapshot('') end
    runtime.combat={}
    runtime.recent_combat={}
    runtime.hits={}
    runtime.dodges={}
    runtime.workers={}
    runtime.meals={}
    runtime.speaker=nil
    runtime.tick=nil
    runtime.last_publish=nil
    runtime.retry_renderer_at=nil
end
function stop_renderer()
    reset()
    clear_events()
    runtime.bridge=nil
    runtime.walking_generation=nil
    runtime.waiting=nil
    walk_mode.stop()
end
function stop()
    stop_renderer()
    if runtime.cooperation then runtime.cooperation.release() end
end
local function can_render()
    return not runtime.host_error and runtime.cooperation and runtime.cooperation.acquire()
end
function cooperation_status()
    if runtime.cooperation then return runtime.cooperation.report() end
    return {connected=false,state=runtime.aw_state or 'unavailable',error=runtime.aw_error}
end
local function same_position(a,b)
    return a.x==b.x and a.y==b.y and a.z==b.z
end
local function observations()
    local feed=runtime.cooperation and runtime.cooperation.motion
    return feed and feed.read()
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

-- React once to the first speaker, using only the unit ID and game time.
-- Never retain the dialogue, a DF object, or a position across map changes.
local function visible_speaker(id)
    local u=df.unit.find(id)
    if not u or not eligible_attacker(u) or dfhack.units.isHidden(u)
        or not (dfhack.units.isCitizen(u) or dfhack.units.isResident(u)) then return end
    if activity.life(observations(),u) then return end
    local p,g=u.pos,df.global
    local vp=g.gps.main_viewport
    local x,y=p.x-g.window_x,p.y-g.window_y
    if vp and p.z==g.window_z and x>0 and y>0 and x<vp.dim_x-1 and y<vp.dim_y-1
        and tile_visible(p) then return u end
end
function speaker_gesture(id)
    if not runtime.enabled or not runtime.bridge or not settings.talk then return end
    local unit=visible_speaker(id)
    if not unit then return end
    local p=unit.pos
    runtime.speaker={id=id,x=p.x,y=p.y,z=p.z,
        tick=df.global.cur_year*403200+df.global.cur_year_tick}
end
local function add_speaker(rows,reacting,tick,wx,wy)
    local s=runtime.speaker
    if not s then return end
    local age=tick-s.tick
    local id=s.id
    local u=visible_speaker(id)
    if age<0 or age>=46 or not u or not same_position(s,u.pos) or reacting[id]
        or runtime.workers[id] or runtime.meals[id] or runtime.combat[id] then
        runtime.speaker=nil
        return
    end
    -- Allow the previous stride to settle, then ease in and return upright.
    if age<16 then return end
    local angle=4500*math.sin(math.pi*(age-16)/30)^2
    if angle<10 then return end
    rows[#rows+1]=('%d %d %d %.0f\n'):format(id,s.x-wx,s.y-wy,angle)
    if not s.shown then s.shown=true;runtime.gestures=(runtime.gestures or 0)+1 end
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

local function sample_worker(unit,previous,tick,stream)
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
    local started
    previous,started=activity.work(stream,unit.id,job.id,tick,previous,working)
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
        return {kind=kind,job=job.id,start=started,last_work=tick,x=p.x,y=p.y,z=p.z,direction=direction}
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
    local fighting,workers,meals={},{},{}
    local stream=observations()
    local right,bottom=wx+vp.dim_x-1,wy+vp.dim_y-1
    local candidates=vp.dim_x>2 and vp.dim_y>2 and
        dfhack.units.getUnitsInBox(wx+1,wy+1,wz,right-1,bottom-1,wz) or {}
    for _,u in ipairs(candidates) do
        local p=u.pos
        if p.z~=wz or p.x<=wx or p.y<=wy or p.x>=right or p.y>=bottom then goto continue end
        local id=u.id
        local attack,dodge
        if settings.combat then
            attack,dodge=combat.sample(u,runtime.combat[id],tick)
            if dodge then runtime.dodges[id]=tick+14 end
            if runtime.dodges[id] and tick<runtime.dodges[id] then goto continue end
        end
        if attack then
            if eligible_attacker(u) and tile_visible(p) then fighting[id]=attack end
        elseif settings.work then
            local life=activity.life(stream,u)
            if life then
                if eligible_attacker(u) and tile_visible(p) and dfhack.units.isCitizen(u)
                    and not dfhack.units.isHidden(u) then
                    meals[id]=activity.meal(u,life,runtime.meals[id],tick)
                    if meals[id] then stream.life_matches=stream.life_matches+1 end
                end
            elseif runtime.bridge.mining_pick_fx then
                workers[id]=sample_worker(u,runtime.workers[id],tick,stream)
            end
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
    runtime.meals=meals
    runtime.tick=tick
end
local function draw()
    if not dfhack.isMapLoaded() or not dfhack.world.isFortressMode() then return end
    if not runtime.enabled then return end
    local tick=df.global.cur_year*403200+df.global.cur_year_tick
    if runtime.retry_renderer_at and dfhack.getTickCount()<runtime.retry_renderer_at then return end
    if not can_render() then return end
    local n,generation=walk_mode.acquire(tick,settings.walk)
    if not n then
        if runtime.cooperation then stop()
        elseif runtime.bridge then reset();runtime.bridge=nil end
        runtime.waiting=generation
        runtime.retry_renderer_at=dfhack.getTickCount()+1000
        return
    end
    if runtime.bridge~=n or runtime.walking_generation~=generation then reset() end
    runtime.bridge=n
    runtime.walking_generation=generation
    runtime.waiting=nil
    runtime.renderer_mode=generation and 'integrated' or 'standalone'
    if not settings.work and not settings.combat and not runtime.speaker and not runtime.last_publish then return end
    if settings.combat and eventful and not eventful.onUnitAttack['dwarf-actions'] then
        eventful.onUnitAttack['dwarf-actions']=on_wound
        eventful.enableEvent(eventful.eventType.UNIT_ATTACK,1)
        eventful.onReport['dwarf-actions']=on_combat_report
        eventful.enableEvent(eventful.eventType.REPORT,1)
    end
    local rows={}
    local wx,wy,wz=df.global.window_x,df.global.window_y,df.global.window_z
    local vp=df.global.gps.main_viewport
    if vp and (settings.work or settings.combat) then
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
        for id,meal in pairs(runtime.meals) do
            if not reacting[id] then
                local angle=activity.angle(meal,tick)
                if math.abs(angle)>10 then
                    rows[#rows+1]=('%d %d %d %.0f\n'):format(id,meal.x-wx,meal.y-wy,angle)
                end
            end
        end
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
    if runtime.speaker then add_speaker(rows,reacting,tick,wx,wy) end
    local data,now=table.concat(rows),dfhack.getTickCount()
    local last=runtime.last_publish
    if last and last.data==data and last.x==wx and last.y==wy and last.z==wz and now>=last.time
        and (#data==0 or now-last.time<150) then return end
    assert(n.work_snapshot(data,wx,wy,wz),'Invalid combat renderer snapshot')
    if #data==0 and not settings.work and not settings.combat then
        runtime.last_publish=nil
        return
    end
    runtime.last_publish={data=data,x=wx,y=wy,z=wz,time=now}
    runtime.publishes=(runtime.publishes or 0)+1
end
Whole=defclass(Whole,overlay.OverlayWidget)
Whole.ATTRS{desc='Walking, work and combat animations.',viewscreens='dwarfmode',default_enabled=true}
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
local function switch_walk(walking)
    if not runtime.enabled or not overlay.isOverlayEnabled(NAME) or
            not dfhack.isMapLoaded() or not dfhack.world.isFortressMode() or not can_render() then
        save_setting('walk',walking)
        return true
    end
    reset()
    runtime.bridge=nil
    runtime.walking_generation=nil
    local tick=df.global.cur_year*403200+df.global.cur_year_tick
    local ok, changed, why=pcall(walk_mode.switch,tick,walking)
    if ok and changed then
        local saved,err=pcall(save_setting,'walk',walking)
        if not saved then
            local reverted,restored=pcall(walk_mode.switch,tick,settings.walk)
            if not reverted or not restored then stop() end
            error(err)
        end
        df.global.gps.force_full_display_count=1
        return true
    else
        dfhack.printerr('Dwarf Actions: '..tostring(ok and why or changed))
        return false
    end
end
function change_setting(key,value)
    assert(settings[key]~=nil and type(value)=='boolean','Invalid Actions setting')
    local changed=settings[key]~=value or (key=='enabled' and runtime.enabled~=value)
    if key=='enabled' then
        if not value then stop() end
        if value and not overlay.isOverlayEnabled(NAME) then
            if not overlay.get_state().db[NAME] then overlay.rescan() end
            local text,code=dfhack.run_command_silent('overlay','enable',NAME)
            assert(code==0,text)
        end
        if changed then save_setting(key,value) end
        runtime.enabled=value
        runtime.error=nil
    elseif not changed then return true
    elseif key=='walk' then
        if not switch_walk(value) then return false,'Unable to switch movement mode' end
    elseif key=='talk' then
        save_setting(key,value)
        if not value then runtime.speaker=nil end
    else
        save_setting(key,value)
        if not settings.combat then clear_events() end
        reset()
    end
    if changed and runtime.cooperation then runtime.cooperation.changed(key,value) end
    return true
end
Controls=defclass(Controls,speed.Speed)
function Controls:walk_mode()
    if runtime.host_error or not runtime.cooperation then return 'speed_only',false end
    return walk_mode.current() or (settings.walk and 'walking' or 'vanilla'),
        runtime.enabled and overlay.isOverlayEnabled(NAME)
end
function Controls:switch_walk() return change_setting('walk',not settings.walk) end
function Controls:animation_settings()
    local choices={}
    local options={{'walk','Walking'},{'work','Work'},{'combat','Combat and hit reactions'}}
    if cooperation_status().connected then options[#options+1]={'talk','DwarfTalk gestures'} end
    for _,entry in ipairs(options) do
        local key=entry[1]
        choices[#choices+1]={text=(settings[key] and '[ON]  ' or '[OFF] ')..entry[2],
            on_select=function() change_setting(key,not settings[key]) end}
    end
    return require('gui.dialogs').showListPrompt('Dwarf Actions','Select an animation to toggle.',
        COLOR_WHITE,choices,nil,nil,40)
end
OVERLAY_WIDGETS={whole=Whole,speed=Controls}
local function connect()
    runtime.cooperation=nil
    walk_mode.bind(nil)
    local supported,why=walk_mode.supported()
    runtime.host_error=not supported and why or nil
    local ok,bridge,reason,detail=pcall(function()
        local module=reqscript('internal/dwarf-actions/anvilweave')
        return module.connect(_ENV,VERSION,walk_mode,
            dfhack.isMapLoaded() and dfhack.world.isFortressMode())
    end)
    -- The speed controls never require a renderer or a resource claim.
    if ok then
        runtime.cooperation=bridge
        runtime.aw_state=reason
        runtime.aw_error=detail
    else
        runtime.aw_state='blocked'
        runtime.aw_error=tostring(bridge)
    end
end
dfhack.onStateChange['dwarf-actions-whole']=function(code)
    if code==SC_MAP_UNLOADED or code==SC_WORLD_UNLOADED then
        stop()
        runtime.cooperation=nil
        runtime.aw_state='waiting_for_fortress'
        runtime.aw_error=nil
        walk_mode.bind(nil)
    elseif code==SC_MAP_LOADED then
        stop()
        connect()
    end
end
if not runtime.discovered then connect();runtime.discovered=true end
if dfhack_flags.module then return end
local args={...}
if args[1]=='speed' then
    local ok,why=speed.set_speed(args[2])
    if not ok then qerror(why) end
    print('Dwarf Actions simulation cap '..tostring(df.global.enabler.fps))
elseif args[1]=='on' or args[1]=='off' then
    change_setting('enabled',args[1]=='on')
    print('Dwarf Actions '..args[1])
elseif args[1]=='anvilweave' then
    local status=cooperation_status()
    if not status.connected then stop();connect()
    elseif status.behavior=='unavailable' then runtime.cooperation.retry() end
    print(json.encode(cooperation_status()))
elseif (args[1]=='walk' or args[1]=='work' or args[1]=='combat' or args[1]=='talk') and (args[2]=='on' or args[2]=='off') then
    if not change_setting(args[1],args[2]=='on') then return end
    print('Dwarf Actions '..args[1]..' '..args[2])
elseif args[1]=='walk' and args[2] then
    local ok,why=walk_mode.configure(args[2],args[3])
    if not ok then qerror(why) end
    print('Dwarf Actions walk '..args[2]..' '..args[3])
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
        speed_only=runtime.host_error~=nil or not runtime.cooperation,
        speed_cap=df.global.enabler and df.global.enabler.fps,
        walk_mode=walk_mode.current(),walking=walk_mode.status(),settings=settings,
        anvilweave=cooperation_status(),gestures=runtime.gestures or 0,
        waiting=runtime.waiting,error=runtime.error or runtime.host_error,
        mining=runtime.mining or 'vanilla',work=runtime.work or 'auto',combat_hits=runtime.hits_confirmed,
        combat_misses=runtime.misses_confirmed,
        native=runtime.bridge and runtime.bridge.work_status() or nil})
else print('dwarf-actions on | off | status | anvilweave | speed 0.3x/0.5x/1x/2x/reset | walk on/off | work on/off | combat on/off | talk on/off | walk angle/duration/facing/creatures/lower <value> | mining ghost/vanilla | work auto/vanilla/flash/ghost') end
