-- Pure state machine. All inputs are copied scalars, never live DF objects.
--@ module = true
local M = {}
local periods = {mine=45, chop=55} -- provisional simulation ticks
local site_work={workshop=true,construction=true,demolition=true}
local function same(a,b)
    return a and b and a.x==b.x and a.y==b.y and a.z==b.z
end
local function copy(p) return {x=p.x,y=p.y,z=p.z} end
function M.new() return {actors={}, tick=nil} end
function M.update(state, samples, tick, work_periods, work_rest_ticks)
    local periods=work_periods or periods
    assert(type(tick)=='number' and tick>=0, 'invalid simulation tick')
    if state.tick and tick<state.tick then state.actors={} end
    state.tick=tick
    local next_actors, output = {}, {}
    for _,s in ipairs(samples) do
        local near=s.pos and s.target and s.pos.z==s.target.z
            and math.abs(s.pos.x-s.target.x)<=1 and math.abs(s.pos.y-s.target.y)<=1
        if periods[s.kind] and s.eligible and s.visible and (s.tool_id or (site_work[s.kind] and s.worksite_id))
            and not s.moving and near then
            local prev=state.actors[s.id]
            -- Require two stationary observations, including after work changes.
            local continuous=prev and prev.job_id==s.job_id and prev.kind==s.kind
                and prev.tool_id==s.tool_id and prev.worksite_id==s.worksite_id
                and same(prev.target,s.target) and same(prev.pos,s.pos)
            local actor={job_id=s.job_id,kind=s.kind,tool_id=s.tool_id,
                worksite_id=s.worksite_id,pos=copy(s.pos),target=copy(s.target),start=continuous and prev.start or tick}
            actor.last_work=s.working and tick or (continuous and prev.last_work or nil)
            local rest=work_rest_ticks and s.tool_id and not s.working and actor.last_work
                and tick-actor.last_work<=work_rest_ticks
            if s.working or continuous then next_actors[s.id]=actor end
            -- Construction/demolition can finish in only a few ticks. Their
            -- checked worksite + active Job action is sufficient to start.
            local immediate=s.kind=='construction' or s.kind=='demolition'
            if (continuous or immediate) and (s.working or rest) then
                local phase=((tick-actor.start)%periods[s.kind])/periods[s.kind]
                output[#output+1]={id=s.id,job_id=s.job_id,kind=s.kind,tool_id=s.tool_id,worksite_id=s.worksite_id,
                    pos=copy(s.pos),target=copy(s.target),phase=phase,rest=rest and true or nil,
                    facing=s.target.x<s.pos.x and -1 or (s.target.x>s.pos.x and 1 or 0)}
            end
        end
    end
    state.actors=next_actors
    return output
end
-- reqscript returns the script environment, while dofile returns M in offline tests.
new=M.new
update=M.update
return M
