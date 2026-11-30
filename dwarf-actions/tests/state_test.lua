local root=...
local core=dofile(root..'/scripts/internal/dwarf-actions/state.lua')
local checks=0
local function check(b,label) checks=checks+1;assert(b,label) end
local function sample()
 return {id=7,job_id=20,kind='mine',tool_id=90,pos={x=1,y=1,z=0},target={x=2,y=1,z=0},eligible=true,visible=true,working=true,moving=false}
end
local state=core.new()
local s=sample()
check(#core.update(state,{s},100)==0,'initial observation must not animate')
local a=core.update(state,{s},101)
check(#a==1 and a[1].facing==1,'stationary work activates facing right')
local phase=a[1].phase
check(core.update(state,{s},101)[1].phase==phase,'paused clock freezes')
s.pos.x=2
check(#core.update(state,{s},102)==0,'movement resets pose')
check(#core.update(state,{s},103)==1,'settled pose resumes')
s.job_id=21
check(#core.update(state,{s},104)==0,'new job resets phase')
check(#core.update(state,{s},105)==1,'new job settles')
s.target.x=1
check(#core.update(state,{s},106)==0,'new target resets phase')
check(core.update(state,{s},107)[1].facing==-1,'left-facing target')
check(#core.update(state,{s},1)==0,'world clock rollback clears old state')
for _,field in ipairs{'eligible','visible','working'} do
 local t=sample();t[field]=false
 check(#core.update(core.new(),{t},1)==0,field..' must exclude')
end
for _,change in ipairs{
 function(t)t.moving=true end,function(t)t.tool_id=nil end,
 function(t)t.target.z=1 end,function(t)t.target.x=9 end,
 function(t)t.kind='haul' end} do
 local st=core.new();local t=sample();core.update(st,{t},1);core.update(st,{t},2);change(t)
 check(#core.update(st,{t},3)==0,'invalid work clears active animation')
end
local st=core.new();s=sample();core.update(st,{s},1);core.update(st,{s},2)
check(#core.update(st,{},3)==0 and next(st.actors)==nil,'missing unit clears state')
s.kind='chop';core.update(st,{s},4)
check(core.update(st,{s},59)[1].phase==0,'chop period wraps')
print(('PASS: %d state checks'):format(checks))
local short=core.new();s=sample();core.update(short,{s},100,{mine=12,chop=12})
check(core.update(short,{s},107,{mine=12,chop=12})[1].phase>.53,'short skilled work reaches strike')
check(core.update(short,{s},112,{mine=12,chop=12})[1].phase==0,'short work cycle wraps')
print('PASS: short whole-sprite work reaches impact before a skilled job finishes')
