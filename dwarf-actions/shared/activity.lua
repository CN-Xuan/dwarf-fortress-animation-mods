--@ module = true
-- Optional AnvilWeave hints. A sampled job never substitutes for the live
-- assignment, target, action slots, or the renderer's visibility checks.
local types={Eat='eating',Drink='drinking',DrinkItem='drinking',Sleep='sleeping',Rest='resting'}

function life(s,u)
    local hint=s and s.lives[u.id]
    if not hint then return end
    local job=u.job.current_job
    if not job or job.id~=hint.job or types[df.job_type[job.job_type]]~=hint.life
        or (job.completion_timer or 0)<=0 then return end
    if hint.life=='sleeping' and u.counters.unconscious<=0 then return end
    local actions=df.unit_action_type
    for _,a in ipairs(u.actions) do
        if a.type==actions.Move or a.type==actions.Attack or a.type==actions.Dodge then return end
    end
    return hint.life
end

function meal(u,kind,previous,tick)
    if (kind~='eating' and kind~='drinking') or u.counters.unconscious~=0 then return end
    local p,job=u.pos,u.job.current_job.id
    if previous and previous.job==job and previous.kind==kind and tick>=previous.start
        and p.x==previous.x and p.y==previous.y and p.z==previous.z then return previous end
    return {kind=kind,job=job,start=tick,x=p.x,y=p.y,z=p.z}
end

function angle(row,tick)
    local sip=row.kind=='drinking'
    local phase=(tick-row.start)%(sip and 66 or 48)
    local duration=sip and 36 or 22
    if phase>=duration then return 0 end
    return (sip and -3900 or 2700)*math.sin(math.pi*phase/duration)^2
end

function work(s,id,job,tick,previous,working)
    local hint=s and s.jobs[id]
    if not hint or hint.job~=job then return previous,tick end
    if hint.complete then return nil,tick end
    if not hint.working then
        if not working then return nil,tick end
        return previous,tick
    end
    -- Job starts sampled between two renders can anchor the first stroke.
    -- Never subtract a world frame from a calendar tick directly.
    local age=hint.tick and s.checked-hint.tick
    if working then
        s.work_matches=s.work_matches+1
        if age and age>=0 and age<=6 then return previous,tick-age end
    end
    return previous,tick
end
