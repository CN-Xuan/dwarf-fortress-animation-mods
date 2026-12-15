--@ module = true
-- Packaged privately in each renderer. Only the current owner subscribes.
local move={'unit.move.start','unit.move.stop','unit.move.step','unit.move.turn','unit.move.zchange'}
local work={'unit.job.change','unit.work.start','unit.work.change','unit.work.stop','unit.work.complete'}
local life={'unit.eat.start','unit.eat.stop','unit.drink.start','unit.drink.stop',
    'unit.sleep.start','unit.sleep.stop','unit.rest.start','unit.rest.stop'}
local key='animation'

-- AW may ship an ABI-compatible renderer for an explicitly tested host.
-- A command-only approval never opens a DLL. Paths are fixed by the client.
local providers={
    actions='dwarf-actions-renderer.dll',
    walking='dwarf-step-native.dll',
}
function renderer_path(kind)
    local entry=dfhack.findScript('anvilweave')
    if not entry or not providers[kind] then return end
    local aw=reqscript('anvilweave')
    if aw.API~=1 or aw.HOST_API~=1 or aw.COMPAT_API~=1 or
            not aw.hostProfiles()['unit-renderer-v1'] or
            not aw.probe{profile='unit-renderer-v1'}.ok or
            not aw.probe{profile='smooth-movement'}.ok then return end
    local base=entry:gsub('\\','/'):match('^(.*)/[^/]+$')
    if not base then return end
    local file=base..'/internal/anvilweave/unit-renderer-v1/'..providers[kind]
    local f=io.open(file,'rb')
    if not f then return end
    f:close()
    return file
end

local function motion(e)
    local p=e.to or e.position
    return {x=p.x,y=p.y,z=p.z,tick=e.tick,moving=e.moving,direction=e.direction}
end

local function baseline(m,s,now)
    -- Seed mid-job activation and periodically drop departed citizens.
    local moves,jobs,lives={},{},{}
    for _,row in ipairs(m:unitsWithState()) do
        if s.walk and row.moving then moves[row.id]=motion(row) end
        if s.work and row.working then jobs[row.id]={job=row.job_id,working=true} end
        if s.life and row.life then lives[row.id]={job=row.job_id,life=row.life} end
    end
    s.moves,s.jobs,s.lives,s.since=moves,jobs,lives,now
end

function new(m,aw)
    local feed={state='idle'}
    local current
    function feed.stop(reason)
        local s=current
        current=nil
        feed.state=reason or 'idle'
        if s then
            for _,name in ipairs(s.names) do pcall(m.off,m,name,key) end
        end
    end

    local function listen(s,names,fn)
        for _,name in ipairs(names) do
            m:on(name,key,function(e)
                if current==s then fn(e,e.unit_id,e.event) end
            end)
            s.names[#s.names+1]=name
        end
    end
    local function attach(s)
        if s.walk then
            listen(s,move,function(e,id,name)
                s.move_events=s.move_events+1
                local r=motion(e)
                local old=s.moves[id]
                if name=='unit.move.turn' then s.turns=s.turns+1;r.turn=e.tick
                elseif old and old.tick==e.tick then r.turn=old.turn end
                local adjacent=math.max(math.abs(e.from.x-r.x),math.abs(e.from.y-r.y),
                    math.abs(e.from.z-r.z))==1
                if name=='unit.move.step' and adjacent then
                    r.fx,r.fy,r.fz=e.from.x,e.from.y,e.from.z
                elseif old and old.tick==e.tick then
                    r.fx,r.fy,r.fz=old.fx,old.fy,old.fz
                end
                -- Start/turn can precede the matching step in this batch.
                -- Carry a known cadence only along an unbroken level path.
                if old and old.phase and old.z==r.z then
                    if old.x==r.x and old.y==r.y then r.phase=old.phase
                    elseif adjacent and old.x==e.from.x and old.y==e.from.y and old.z==e.from.z then
                        r.phase=old.phase+1
                    end
                end
                s.moves[id]=r
            end)
        end
        if s.work then
            listen(s,work,function(e,id,name)
                s.work_events=s.work_events+1
                if name=='unit.work.complete' then
                    local old=s.jobs[id]
                    if not old or old.job==e.job_id then s.jobs[id]={job=e.job_id,complete=true} end
                elseif name=='unit.job.change' then
                    s.jobs[id]=nil
                    if s.lives[id] and s.lives[id].job~=e.job_id then s.lives[id]=nil end
                else
                    s.jobs[id]={job=e.job_id,working=e.working,tick=e.tick}
                end
            end)
        end
        if s.life then
            listen(s,life,function(e,id,name)
                s.life_events=s.life_events+1
                if name:sub(-5)=='start' then
                    s.lives[id]={job=e.job_id,life=e.life}
                elseif s.lives[id] and s.lives[id].job==e.job_id then
                    s.lives[id]=nil
                end
            end)
        end
        baseline(m,s,df.global.world.frame_counter)
    end

    function feed.start(walking,working,living)
        feed.stop()
        local s={walk=walking,work=working,life=living and aw.LIFE_API==1,
            names={},moves={},jobs={},lives={},move_events=0,turns=0,work_events=0,life_events=0,
            steps=0,resumed=0,work_matches=0,life_matches=0}
        if not (s.walk or s.work or s.life) then return end
        current=s
        if pcall(attach,s) then feed.state='active' else feed.stop('unavailable') end
    end
    local function check(s,tick)
        for _,name in ipairs(s.names) do
            if not m:isListening(name,key) then error('missing animation listener') end
        end
        if tick<s.since or tick-s.since>=600 then baseline(m,s,tick) end
        s.checked=tick
    end
    function feed.read()
        local s=current
        if not s then return end
        local tick=df.global.world.frame_counter
        if tick~=s.checked and not pcall(check,s,tick) then
            feed.stop('unavailable')
            return
        end
        return s
    end
    function feed.report()
        local s=current
        if s and not pcall(check,s,df.global.world.frame_counter) then
            feed.stop('unavailable')
            s=nil
        end
        if not s then return {behavior=feed.state} end
        return {behavior=feed.state,movement=s.walk,work=s.work,life=s.life,
            move_events=s.move_events,turns=s.turns,work_events=s.work_events,
            life_events=s.life_events,steps=s.steps,resumed=s.resumed,
            work_matches=s.work_matches,life_matches=s.life_matches}
    end
    return feed
end
