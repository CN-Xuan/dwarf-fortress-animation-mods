-- Run with Lua 5.3 from the combined repository root.
local root=... or 'dwarf-actions'
local world={frame_counter=10}
local env=setmetatable({df={global={world=world},job_type={[1]='Eat',[2]='DrinkItem',[3]='Sleep',
    [4]='Rest',[5]='Dig',[6]='Drink'},unit_action_type={Move=1,Attack=2,Dodge=3}}},{__index=_G})
assert(loadfile(root..'/shared/activity.lua','t',env))()
assert(loadfile(root..'/../dwarf-step/scripts/animation-events.lua','t',env))()
local callbacks={}
local m={}
function m:on(name,key,fn)
    assert(key=='animation' and not callbacks[name])
    if name==self.fail then error('cannot attach') end
    callbacks[name]=fn
end
function m:isListening(name,key) return key=='animation' and callbacks[name]~=nil end
function m:off(name,key) assert(key=='animation');callbacks[name]=nil end
function m:unitsWithState()
    if self.fail=='snapshot' then error('cannot query') end
    return {{id=8,life='eating',job_id=88,tick=world.frame_counter},
        {id=9,working=true,job_id=99,tick=world.frame_counter}}
end
local aw={LIFE_API=1}
local feed=env.new(m,aw)
local job={job_type=1,id=88,completion_timer=42}
local u={id=8,pos={x=1,y=2,z=3},job={current_job=job},actions={},counters={unconscious=0}}
local function event(name,data)
    data.event=name;data.tick=world.frame_counter;data.unit_id=8
    callbacks[name](data)
end
feed.start(true,true,true)
local s=feed.read()
assert(s and env.life(s,u)=='eating' and s.jobs[9].working)
local old=callbacks['unit.move.step']
local function movement(name,x)
    event('unit.move.'..name,{moving=name~='stop',from={x=1,y=2,z=3},to={x=x,y=2,z=3},direction='E'})
end
movement('start',1);s.moves[8].phase=7
movement('turn',2);movement('step',2)
assert(s.moves[8].phase==8)
assert(s.moves[8].turn==10 and s.moves[8].fx==1 and s.moves[8].direction=='E')
movement('stop',2)
assert(s.moves[8].moving==false and s.move_events==4)
world.frame_counter=11
movement('step',30)
assert(not s.moves[8].fx and not s.moves[8].phase,'relocation is not a shared step')
for _,a in ipairs{1,2,3} do
    u.actions={{type=a}}
    assert(not env.life(s,u))
end
u.actions={}
job.completion_timer=0
assert(not env.life(s,u))
job.completion_timer=42
job.id=123
assert(not env.life(s,u))
job.id=88
for _,spec in ipairs{{1,'eat','eating'},{2,'drink','drinking'},{6,'drink','drinking'},
        {3,'sleep','sleeping'},{4,'rest','resting'}} do
    job.job_type=spec[1]
    event('unit.'..spec[2]..'.start',{life=spec[3],job_id=88})
    if spec[2]=='sleep' then assert(not env.life(s,u));u.counters.unconscious=1 end
    assert(env.life(s,u)==spec[3])
    local meal=env.meal(u,spec[3],nil,0)
    if spec[2]=='eat' or spec[2]=='drink' then
        assert(env.meal(u,spec[3],meal,2)==meal)
        assert(env.angle(meal,0)==0 and env.angle(meal,40)==0)
        assert((env.angle(meal,10)>0)==(spec[2]=='eat'))
        u.pos.x=u.pos.x+1
        assert(env.meal(u,spec[3],meal,3).start==3)
    else assert(not meal) end
    u.counters.unconscious=0
    event('unit.'..spec[2]..'.stop',{life=spec[3],job_id=88})
    assert(not env.life(s,u))
end
event('unit.work.start',{job_id=9,working=true})
world.frame_counter=14
assert(feed.read()==s and select(2,env.work(s,8,9,100,nil,true))==97)
assert(select(2,env.work(s,8,10,100,nil,true))==100)
event('unit.work.change',{job_id=10,working=true})
event('unit.work.complete',{job_id=9})
assert(s.jobs[8].job==10 and s.jobs[8].working)
event('unit.work.stop',{job_id=10,working=false})
assert(not env.work(s,8,10,100,{},false))
event('unit.job.change',{job_id=11})
assert(not s.jobs[8])
world.frame_counter=1
assert(not feed.read().moves[8])
feed.start(false,true,true)
assert(not callbacks['unit.move.step'] and callbacks['unit.work.start'])
old({},8)
assert(feed.report().move_events==0)
callbacks['unit.work.start']=nil
world.frame_counter=2
assert(not feed.read() and feed.state=='unavailable' and not next(callbacks))
for _,why in ipairs{'unit.rest.stop','snapshot'} do
    m.fail=why;feed.start(true,true,true)
    assert(not feed.read() and not next(callbacks))
end
m.fail=nil;aw.LIFE_API=nil
feed.start(true,true,true)
assert(feed.read().walk and not callbacks['unit.eat.start'])
feed.stop()
assert(not feed.read() and not next(callbacks))
print('PASS: movement, work, meals, sleep, rest, late callbacks and feed loss')
