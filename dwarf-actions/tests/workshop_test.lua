local root=...
local mockdf={job_type={CustomReaction=2,ConstructBuilding=4,DestroyBuilding=5,RemoveConstruction=6,attrs={[1]={type=1},[2]={type=2},[3]={type=3},[4]={type=4}}},
    job_type_class={[1]='Manufacture',[2]='Misc',[3]='Hauling',[4]='Building'},
    building_workshopst={is_instance=function(_,b)return b.kind=='workshop'end},
    building_furnacest={is_instance=function(_,b)return b.kind=='furnace'end}}
local env=setmetatable({df=mockdf,dfhack={job={getHolder=function(j)return j.holder end}}},{__index=_G})
local workshops=assert(loadfile(root..'/bridge/workshops.lua','t',env))()
local b={id=7,kind='workshop',x1=10,x2=12,y1=10,y2=12,z=1}
local pos={x=11,y=11,z=1};local j={job_type=1,holder=b}
assert(workshops.get_site(j,pos)==b,'manufacturing at workshop')
j.job_type=2;assert(workshops.get_site(j,pos)==b,'custom workshop reaction')
j.job_type=3;assert(not workshops.get_site(j,pos),'hauling must not animate')
j.job_type=4;assert(not workshops.get_site(j,pos),'constructing workshop must not animate')
j.job_type=1;pos.x=9;assert(not workshops.get_site(j,pos),'fetching outside workshop')
pos.x=11;pos.z=2;assert(not workshops.get_site(j,pos),'wrong z level')
pos.z=1;b.kind='furnace';assert(workshops.get_site(j,pos)==b,'furnace manufacturing')
b.kind='bed';assert(not workshops.get_site(j,pos),'other building excluded')
j.job_type=4;pos.x=9;assert(workshops.get_construction_site(j,pos)==b,'construction next to building')
pos.x=8;assert(not workshops.get_construction_site(j,pos),'distant material fetching excluded')
pos.x=11;j.job_type=5;assert(workshops.get_demolition_site(j,pos)==b,'building demolition')
j={id=80,job_type=6,pos={x=12,y=11,z=1}};assert(workshops.get_demolition_site(j,pos).id==-81,'map construction without building holder')
j.pos.x=30;assert(not workshops.get_demolition_site(j,pos),'walking toward demolition target excluded')
local core=dofile(root..'/scripts/internal/dwarf-actions/state.lua')
local motion=dofile(root..'/bridge/motion.lua')
local s={id=1,job_id=2,kind='workshop',worksite_id=7,pos={x=11,y=11,z=1},target={x=11,y=11,z=1},eligible=true,visible=true,working=true,moving=false}
local state=core.new();assert(#core.update(state,{s},100,motion.periods)==0)
local a=core.update(state,{s},101,motion.periods)[1];assert(a and a.kind=='workshop' and a.worksite_id==7,'workshop needs no held tool')
assert(core.update(state,{s},101,motion.periods)[1].phase==a.phase,'paused work phase is frozen')
s.working=false;assert(#core.update(state,{s},102,motion.periods)==0,'waiting must not draw')
s.working=true;assert(core.update(state,{s},103,motion.periods)[1].phase==3/320,'short action gap retains workshop phase')
s.worksite_id=8;assert(#core.update(state,{s},104,motion.periods)==0,'changed workshop resets phase')
s.moving=true;assert(#core.update(state,{s},105,motion.periods)==0 and not next(state.actors),'walking clears work')
s.moving=false;s.kind='mine';s.worksite_id=8;assert(#core.update(state,{s},106,motion.periods)==0,'workshop identity cannot replace mining tool')
for i=0,320 do local v=motion.angle('workshop',i/320,0);assert(v<=.000001 and v>=-3.000001,'approved workshop amplitude')end
for _,phase in ipairs{.27,.45} do assert(math.abs(motion.angle('workshop',phase,0)+2)<1e-8,'two gentle processing rises')end
for _,phase in ipairs{.18,.36,.54} do assert(math.abs(motion.angle('workshop',phase,0)+3)<1e-8,'front lean endpoints')end
for _,kind in ipairs{'construction','demolition'} do
    s.kind=kind;s.moving=false;local st=core.new();assert(#core.update(st,{s},200,motion.periods)==1,'brief site work starts without an extra tick delay')
    assert(core.update(st,{s},201,motion.periods)[1].kind==kind,'site work needs no handheld tool')
    assert(math.abs(motion.angle(kind,.13,0)-motion.angle('workshop',.27,0))<1e-8,'same approved workshop pose, begin already leaning for brief site work')
    assert(#core.update(st,{},202,motion.periods)==0,'cancelled site work clears')
end
print('PASS: workshop/construction/demolition eligibility, no hauling, movement/cancellation cleanup, pause and approved two-bob pose')
