--@ module = true
local wind_ticks,return_ticks=21,16
local hit_ticks=16

local function held_item(unit,item_id)
    for _,entry in ipairs(unit.inventory) do
        if entry.mode==df.inv_item_role_type.Weapon and entry.item.id==item_id then return entry.item end
    end
end

local function attack_kind(item,index)
    if item:getType()==df.item_type.SHIELD then return 'impact' end
    if not (df.item_weaponst:is_instance(item) or df.item_toolst:is_instance(item)) then return end
    local attacks=item.subtype and item.subtype.attacks
    local raw=attacks and index>=0 and index<#attacks and attacks[index]
    if not raw then return end
    local verb=raw.verb_2nd:lower()
    if verb=='lash' or verb=='whip' then return 'lash' end
    if verb=='stab' or verb=='thrust' or verb=='pierce' then return 'thrust' end
    if verb=='hack' or verb=='slash' or verb=='slice' or verb=='cut' then return 'slash' end
    if verb=='bash' or verb=='slap' then return 'impact' end
    if not raw.edged then return 'impact' end
    return raw.penetration>=raw.contact*8 and 'thrust' or 'slash'
end

function target_direction(pos,target)
    if target.x~=pos.x then
        local side=target.x<pos.x and -1 or 1
        if target.y~=pos.y then return side*(target.y>pos.y and 3 or 4) end
        return side
    end
    if target.y~=pos.y then return target.y<pos.y and -2 or 2 end
    return 0
end

function dodging(unit)
    for _,action in ipairs(unit.actions) do
        if action.type==df.unit_action_type.Dodge or action.type==df.unit_action_type.Jump then return true end
    end
    return false
end

local function finish_strike(unit,previous,tick)
    if not previous or previous.phase>=1 or tick<previous.tick or previous.phase<.38 then return end
    local pos=unit.pos
    if pos.x~=previous.x or pos.y~=previous.y or pos.z~=previous.z then return end
    local recover_at=previous.recover_at or previous.strike_at
    if not recover_at or tick<recover_at or tick>=recover_at+return_ticks then return end
    if not held_item(unit,previous.tool) then return end
    previous.recover_at=recover_at
    previous.phase=.5+.5*(tick-recover_at)/return_ticks
    previous.tick=tick
    return previous
end

function sample(unit,previous,tick)
    local pos=unit.pos
    local attack
    local types=df.unit_action_type
    for _,action in ipairs(unit.actions) do
        local kind=action.type
        -- Return the dodge flag so the caller need only scan the action list once.
        if kind==types.Dodge or kind==types.Jump then return nil,true end
        if kind==types.Attack and action.data.attack.attack_item_id>=0 then
            if not attack or action.data.attack.timer1<attack.data.attack.timer1 then attack=action end
        end
    end
    if not attack then return finish_strike(unit,previous,tick) end
    local data=attack.data.attack
    local target=df.unit.find(data.target_unit_id)
    if not target or target.pos.z~=pos.z or math.abs(target.pos.x-pos.x)>1 or math.abs(target.pos.y-pos.y)>1 then return end
    local direction=target_direction(pos,target.pos)
    if direction==0 then return end
    local item=held_item(unit,data.attack_item_id)
    local kind=item and attack_kind(item,data.attack_id)
    if not kind then return end

    local phase,recover_at,strike_at=0,nil,nil
    if data.timer1>0 then
        phase=.5*math.max(0,1-(data.timer1-1)/(wind_ticks-1))
        strike_at=tick+data.timer1-1
    elseif data.timer2>0 then
        recover_at=previous and previous.action==attack.id and previous.recover_at or tick
        phase=.5+.5*math.min(1,(tick-recover_at)/return_ticks)
    else return end
    return {id=unit.id,target=target.id,action=attack.id,tool=data.attack_item_id,
        x=pos.x,y=pos.y,z=pos.z,direction=direction,kind=kind,
        target_x=target.pos.x,target_y=target.pos.y,
        phase=phase,recover_at=recover_at,strike_at=strike_at,tick=tick,
        outcome=previous and previous.action==attack.id and previous.outcome or nil}
end

function reaction(attacker,defender,tick,miss)
    local x,y=defender.x-attacker.x,defender.y-attacker.y
    if attacker.z~=defender.z or math.abs(x)>1 or math.abs(y)>1 or x==0 and y==0 then return end
    local scale=x~=0 and y~=0 and .7071 or 1
    return {x=defender.x,y=defender.y,z=defender.z,dx=x*scale,dy=y*scale,tick=tick,miss=miss}
end

function hit_pose(hit,tick)
    local age=tick-hit.tick
    if hit.miss then
        if age<0 or age>=10 then return end
        local slide=age<2 and (.55+.45*age/2) or ((10-age)/8)^2
        return 0,65*hit.dx*slide,65*hit.dy*slide,0
    end
    if age<0 or age>=hit_ticks then return end
    local recoil=age<3 and (.60+.4*age/3) or ((hit_ticks-age)/(hit_ticks-3))^2
    local tint=math.max(0,1-age/9)
    return 9300*hit.dx*recoil,140*hit.dx*recoil,105*hit.dy*recoil,207*tint
end

local function ease(lo,hi,phase)
    return lo+(hi-lo)*phase*phase*(3-2*phase)
end

function attack_angle(a)
    local phase=a.phase
    local sign=a.direction>0 and 1 or -1
    local magnitude=math.abs(a.direction)==2 and .62 or 1
    local angle
    if phase<.34 then angle=ease(0,-4500,phase/.34)
    elseif phase<.43 then angle=-4500
    elseif phase<.50 then angle=ease(-4500,11600,(phase-.43)/.07)
    elseif phase<.58 then angle=11600
    elseif phase<1 then angle=ease(11600,0,(phase-.58)/.42)
    else angle=0 end
    return angle*sign*magnitude
end

function report_outcome(report)
    local types=df.announcement_type
    local kind=report.type
    if kind==types.COMBAT_JUMP_DODGE_STRIKE then return 'dodge' end
    if kind==types.COMBAT_PARRY or kind==types.COMBAT_BLOCK or kind==types.COMBAT_EVENT_ATTACK_INTERRUPTED then
        return 'prevented'
    end
    -- DF also uses COMBAT_DODGE for a plain "attacker misses defender" report.
    local line=report.text:lower()
    if line:match(' misses[%.!]?$') or line:match(' misses [^,;%.!?]+[%.!]?$') or
        line=='misses!' or line=='未击中' or line=='未擊中' or
        line:find('但未击中',1,true) or line:find('但没有击中',1,true) or
        line:find('但沒有擊中',1,true) or line:find('但揮空了',1,true) or line:find('但挥空了',1,true) then
        return 'miss'
    end
    if kind==types.COMBAT_DODGE then return 'dodge' end
end

function strike_alpha(phase)
    if phase<.45 or phase>=.79 then return 0 end
    if phase<=.60 then return 240 end
    return math.floor(240*(.79-phase)/.19+.5)
end

function thrust_effect(phase)
    if phase<.45 or phase>=.69 then return 0,0 end
    local travel=math.min(1,(phase-.45)/.115)
    local alpha
    if phase<.50 then alpha=161+85*(phase-.45)/.05
    elseif phase<=.55 then alpha=246
    else
        local remaining=(.69-phase)/.14
        alpha=246*remaining*remaining
    end
    return math.floor(alpha+.5),math.floor(travel*1000+.5)
end

function effect(a,renderer)
    if a.kind=='thrust' then
        if renderer.combat_spear_fx then return thrust_effect(a.phase) end
        return 0
    end
    if not renderer.combat_strike_fx then return 0 end
    if a.kind=='impact' and renderer.combat_attack_variants then
        if a.phase<.49 or a.phase>=.72 then return 0 end
        return math.floor(255*((.72-a.phase)/.23)^2+.5)
    end
    return strike_alpha(a.phase)
end
