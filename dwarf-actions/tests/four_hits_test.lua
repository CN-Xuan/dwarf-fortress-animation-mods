local root=...
local motion=dofile(root..'/bridge/motion.lua')
local state=dofile(root..'/scripts/internal/dwarf-actions/state.lua')
assert(motion.periods.mine==108,'mining phrase lasts 108 simulation ticks')
local function impacts(samples,direction)
    local count,inside=0,false
    for i=0,samples do
        local angle=motion.angle('mine',i/samples,direction)*(direction==1 and -1 or 1)
        assert(angle>=-6.000001 and angle<=3.000001,'tap amplitude')
        local hit=angle<=-5.99
        if hit and not inside then count=count+1 end
        inside=hit
    end
    return count
end
for _,side in ipairs{-1,1} do
    assert(impacts(4800,side)==4,'four separate impacts per phrase')
    assert(impacts(motion.periods.mine,side)==4,'all four impacts survive simulation tick sampling')
end
assert(motion.angle('mine',0,-1)==0 and motion.angle('mine',.99,-1)==0,'start/end upright')
assert(motion.angle('chop',.55,-1)==-9,'chopping retains original impact')
local starts=0
local previous=0
for tick=0,motion.periods.mine-1 do
    local frame=motion.swing_frame('mine',tick/motion.periods.mine)
    assert(frame and frame>=0 and frame<24,'the layered pose stays active for the entire phrase')
    if frame>0 and previous==0 then starts=starts+1 end
    previous=frame
end
assert(starts==4,'layered mining has four swings in the same period')
for _,phase in ipairs{.22,.45,.68,.91,.99} do
    assert(motion.swing_frame('mine',phase)==0,'rests hold the same ready pose')
end
assert(motion.periods.chop==36 and motion.swing_frame('chop',.5)==12,'tree chopping advances through one complete swing')
local origin={x=10,y=10}
assert(motion.swing_direction(origin,{x=11,y=10})==1 and motion.swing_direction(origin,{x=9,y=10})==-1)
assert(motion.swing_direction(origin,{x=10,y=11})==2 and motion.swing_direction(origin,{x=10,y=9})==-2)
assert(motion.swing_direction(origin,{x=11,y=11})==3 and motion.swing_direction(origin,{x=9,y=11})==-3)
assert(motion.swing_direction(origin,{x=11,y=9})==4 and motion.swing_direction(origin,{x=9,y=9})==-4)
local worker={job_id=1,tool_id=3,kind='mine',pos={x=10,y=10,z=0},target={x=11,y=10,z=0}}
local posed=motion.work_swing(nil,worker,100,77)
assert(posed.facing==1 and posed.turning and posed.frame==0,'the miner faces right before lifting the tool')
posed=motion.work_swing(posed,worker,104,77)
assert(posed.turning and posed.frame==0,'turning holds the original grip')
posed=motion.work_swing(posed,worker,107,77)
assert(not posed.turning and posed.frame>0 and posed.facing==1,'lifting starts after turning')
worker.target={x=9,y=11,z=0}
posed=motion.work_swing(posed,worker,108,77)
assert(posed.facing==-1 and posed.direction==-3 and posed.frame==0,'a new target restarts the turn with the same tool')
local s={id=1,job_id=2,kind='mine',tool_id=3,pos={x=1,y=1,z=0},target={x=2,y=1,z=0},eligible=true,visible=true,working=true,moving=false}
local st=state.new();state.update(st,{s},100,motion.periods)
local phase=state.update(st,{s},110,motion.periods)[1].phase
assert(state.update(st,{s},110,motion.periods)[1].phase==phase,'pause freezes rhythm')
s.working=false;assert(#state.update(st,{s},111,motion.periods)==0,'no draw between actual actions')
s.working=true;assert(state.update(st,{s},112,motion.periods)[1].phase==12/motion.periods.mine,'gap does not restart first tap')
s.job_id=4;assert(#state.update(st,{s},113,motion.periods)==0,'new job resets phrase')
s.moving=true;assert(#state.update(st,{s},114,motion.periods)==0 and not next(st.actors),'walking clears phrase')
local held=state.new()
s.moving=false
s.working=true
state.update(held,{s},200,motion.periods,4)
state.update(held,{s},201,motion.periods,4)
s.working=false
assert(state.update(held,{s},205,motion.periods,4)[1].rest,'same stationary job holds its ready pose briefly')
assert(#state.update(held,{s},206,motion.periods,4)==0,'a sustained interruption clears the ready pose')
s.job_id=5
assert(#state.update(held,{s},207,motion.periods,4)==0,'a new task does not inherit the previous ready pose')
print('PASS: four mining impacts, mirrored direction, short action gaps, pause, new job and movement')
