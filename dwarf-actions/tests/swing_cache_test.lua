local root=...
local now,started,uploaded=1000,{},{}
local units={}
for id=1,9 do
    units[id]={id=id,texpos={[0]={[0]=1,1},[1]={[0]=1,1},[2]={[0]=1,1}},
        inventory={{mode=1,item={id=id+100}}},flags4={}}
end
local probe={version='0.2.0-playtest.2-5317',stop=function() return true end,
    capture=function(id) started[#started+1]=id;return {ok=true} end,
    status=function() return {records=4,dropped=0} end,
    build_targeted_swing=function() return {ok=true,kind='mine',exact_rest_match=true,anchor_x=1,anchor_y=0} end}
local env=setmetatable({
    df={global={pause_state=false},inv_item_role_type={Weapon=1},unit={find=function(id)return units[id] end},
        sizeof=function(unit)return 1,unit.id end},
    dfhack={getTickCount=function()return now end,getConfigPath=function()return '/fake' end,
        findScript=function()return '/fake/dwarf-actions.lua' end,filesystem={mkdir=function()end}},
    package={loadlib=function()return function()return probe end end},
    io={open=function()return {read=function()return 'test atlas' end,close=function()end} end},
    os={remove=function()end},
},{__index=_G})
assert(loadfile(root..'/bridge/swings.lua','t',env))()
local bridge={targeted_swings=true,swing_replace=true,swing_atlas=function(id,texture,pixels,victim)
    uploaded[#uploaded+1]={id=id,victim=victim};return true
end}
local state=env.new()
local candidates={}
for id=1,9 do
    candidates[id]={id=id,kind='mine',tool=id+100,active=true}
    if id<=8 then state.cache[id]={texpos=1,tool=id+100,appearance='1,1,1,1,1,1',order=id} end
end
state.order=8
env.update(state,bridge,candidates)
assert(#started==0,'Active workers must retain all eight atlas slots')
candidates[8].active=false
now=1400;env.update(state,bridge,candidates)
assert(#started==0,'A brief pause in a task must keep its atlas')
now=2000;env.update(state,bridge,candidates)
assert(#started==1 and started[1]==9,'An active worker should take the idle slot')
now=2020;env.update(state,bridge,candidates)
now=2100;env.update(state,bridge,candidates)
assert(#uploaded==1 and uploaded[1].victim==8 and state.cache[1] and not state.cache[8] and state.cache[9])
now=2550;env.update(state,bridge,candidates)
assert(#started==1,'Capture throttle was bypassed')
print('PASS: swing slots protect workers, keep brief rests, and evict the same idle slot on both sides')
