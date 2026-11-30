--@ module = true
-- Four mining taps per phrase. Simulation time owns the phase; no audio hook.
local M={periods={mine=108,chop=36,workshop=320,construction=320,demolition=320},mining_hits=4}
local function ease(a,b,t) return a+(b-a)*t*t*(3-2*t) end
local function mining(phase)
    for i=0,3 do
        local t=(phase-i*.23)/.21
        if t>=0 and t<1 then
            if t<.28 then return ease(0,3,t/.28)
            elseif t<.46 then return ease(3,-6,(t-.28)/.18)
            elseif t<.58 then return -6
            else return ease(-6,0,(t-.58)/.42) end
        end
    end
    return 0
end
function M.angle(kind,phase,direction)
    local angle
    if kind=='mine' then angle=mining(phase%1)
    elseif kind=='workshop' or kind=='construction' or kind=='demolition' then
        -- Same 3-degree/two-bob pose as prototype/workshop.html. Start at
        -- the approach rather than waiting through the initial idle segment.
        local p=(phase+(kind=='workshop' and .16 or .30))%1
        if p<.16 then angle=0
        elseif p<.34 then angle=ease(0,-3,(p-.16)/.18)
        elseif p<.70 then angle=-2.5-.5*math.cos((p-.34)/.36*math.pi*4)
        elseif p<.92 then angle=ease(-3,0,(p-.70)/.22)
        else angle=0 end
    elseif phase<.35 then angle=ease(0,7,phase/.35)
    elseif phase<.53 then angle=ease(7,-9,(phase-.35)/.18)
    elseif phase<.62 then angle=-9
    else angle=ease(-9,0,(phase-.62)/.38) end
    return angle*(direction==1 and -1 or 1)
end
function M.breathing(tick,id,since)
    local seed=(id*2654435761)&0xffffffff
    local period=260+((seed>>24)%91)
    local offset=((seed~(seed>>16))&0xffff)%period
    local phase=((tick+offset)%period)/period
    local expansion=0
    if phase<.31 then expansion=ease(0,50,phase/.31)
    elseif phase<.37 then expansion=50
    elseif phase<.82 then expansion=ease(50,0,(phase-.37)/.45) end
    return math.floor(ease(0,expansion,math.min(1,math.max(0,tick-since)/24))+.5)
end
function M.swing_frame(kind,phase)
    if kind=='chop' then return math.min(23,math.floor(phase*24)) end
    if kind~='mine' then return end
    local strike=math.floor(phase/.23)
    local stroke=(phase-strike*.23)/.21
    if strike<4 and stroke<1 then return math.floor(stroke*24) end
    -- Keep the tool in the ready pose for the rest between strikes.
    return 0
end
function M.swing_direction(pos,target)
    if target.x~=pos.x then
        local side=target.x<pos.x and -1 or 1
        if target.y~=pos.y then return side*(target.y>pos.y and 3 or 4) end
        return side
    end
    if target.y~=pos.y then return target.y<pos.y and -2 or 2 end
    return 0
end
local TURN_TICKS=5
function M.work_swing(previous,actor,tick,atlas)
    local direction=M.swing_direction(actor.pos,actor.target)
    local side=math.abs(direction)
    local facing=(side==1 or side==3 or side==4) and (direction>0 and 1 or -1) or 0
    local continuous=previous and previous.job_id==actor.job_id and previous.direction==direction and
        previous.tool_id==actor.tool_id and previous.atlas==atlas and tick>=previous.started and
        previous.x==actor.pos.x and previous.y==actor.pos.y and previous.z==actor.pos.z
    local started=continuous and previous.started or tick
    local elapsed=tick-started-(facing~=0 and TURN_TICKS or 0)
    local phase=(math.max(0,elapsed)%M.periods[actor.kind])/M.periods[actor.kind]
    return {job_id=actor.job_id,tool_id=actor.tool_id,atlas=atlas,started=started,direction=direction,
        x=actor.pos.x,y=actor.pos.y,z=actor.pos.z,phase=phase,facing=facing,
        turning=facing~=0 and elapsed<0,frame=actor.rest and 0 or M.swing_frame(actor.kind,phase)}
end
function M.walk_held_arms(unit)
    local modes=df.inv_item_role_type
    local held=0
    for _,item in ipairs(unit.inventory) do
        if item.mode==modes.Weapon or item.mode==modes.Hauled then
            local index=item.body_part_id
            local plan=unit.body.body_plan
            local part=plan and index>=0 and plan.body_parts[index]
            if not part then return 3 end
            if part.token=='RH' then held=held|1
            elseif part.token=='LH' then held=held|2
            else return 3 end
            if held==3 then return held end
        end
    end
    return held
end
angle=M.angle
breathing=M.breathing
swing_frame=M.swing_frame
swing_direction=M.swing_direction
work_swing=M.work_swing
walk_held_arms=M.walk_held_arms
periods=M.periods
mining_hits=M.mining_hits
return M
