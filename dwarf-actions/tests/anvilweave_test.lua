-- Lua 5.3, repository root. No game, DLL or third-party mod required.
local root = ... or 'dwarf-actions'
local id,slot='dwarf_actions_playtest','dwarf.pose'
local aw={API=1,COOP_API=1,VERSION='1.1.1'}
local env=setmetatable({dfhack={findScript=function() return nil end}}, {__index=_G})
function env.reqscript(name) assert(name=='anvilweave');return aw end
assert(loadfile(root..'/shared/anvilweave.lua','t',env))()
local rt={enabled=true,settings={walk=true,work=true,combat=true,talk=false}}
local host={runtime=rt}
local m,features={},{}
local walk={current=function() return 'walking' end,status=function() return {active=true} end,
    get_gait=function(req) return req.id end,bind=function(handle) assert(handle==m) end}
local function connect(fortress) return env.connect(host,'0.8.1',walk,fortress) end
assert(select(2,connect(true))=='missing')
env.dfhack.findScript=function() return 'anvilweave.lua' end
assert(select(2,connect(true))=='incompatible')
aw.CLAIM_API=1
function aw.register(key,meta)
    assert(key==id and meta.version=='0.8.1' and meta.optional.anvilweave=='^1.1.1')
    if aw.HOST_API then
        assert(not meta.compatibility.dfhack and not meta.compatibility.df)
        assert(meta.compatibility.features.native_renderer.profile=='unit-renderer-v1')
        assert(meta.compatibility.features.native_renderer.plugins['smooth-movement'])
    else assert(not meta.compatibility) end
end
assert(select(2,connect(false))=='waiting_for_fortress')
function aw.tryMod() return nil,'duplicate ID' end
local _,reason,detail=connect(true)
assert(reason=='blocked' and detail=='duplicate ID')
function aw.tryMod(key,api) assert(key==id and api==1);return m end
aw.COMPAT_API=1
assert(select(2,connect(true))=='speed_only')
aw.HOST_API,aw.COMPONENT_API=1,1
function aw.hostProfiles() return {['unit-renderer-v1']={}} end
function m:canUse(feature)
    assert(feature=='native_renderer')
    return self.plugin==true,'missing plugin'
end
local blocked,state,why=connect(true)
assert(not blocked and state=='speed_only' and why=='missing plugin' and not m.owner)
m.plugin=true
rt.host_error='renderer not approved'
assert(select(2,connect(true))=='speed_only' and not m.owner)
rt.host_error=nil
function m:feature(key,label,get,set) features[key]={get=get,set=set} end
function m:enabled(key)
    assert(not self.stale and self.busy~=key)
    return features[key].get(self)
end
function m:provide(key,fn) self[key]=fn end
function m:listen(source,topic,key,fn)
    assert(source=='dwarf_talk' and topic=='dialogue.delivered')
    self.delivered=fn
end
function m:claim(key,priority,lost)
    assert(key==slot and priority==20)
    self.lost=lost
    self.owner=self.owner or id
    return self.owner==id,self.owner
end
function m:owns(key) assert(key==slot);return self.owner==id end
function m:holder(key) assert(key==slot);return self.owner end
function m:release(key)
    assert(key==slot)
    if self.owner==id then self.owner=nil;self.lost(key,nil,'released') end
end
function m:emit(topic,event) assert(topic=='animation.changed');self.changed=event end
local stops,speakers=0,0
function host.stop_renderer() assert(not rt.fail);stops=stops+1 end
function host.speaker_gesture(unit) assert(unit==42);speakers=speakers+1 end
local bridge
function host.change_setting(key,value)
    rt.settings[key]=value
    bridge.changed(key,value)
    return true
end
bridge=assert(connect(true))
assert(bridge.report().state=='idle' and m.gait({id=42})==42)
for _,key in ipairs{'enabled','work','combat','talk','walk'} do
    assert(m:enabled(key)==(key~='talk'))
end
m.owner='other'
assert(not bridge.acquire() and not bridge.acquire() and m.status().state=='waiting')
m.owner=id
assert(bridge.acquire() and m.status().walking and m.status().owner==id)
m.delivered{speaker_id=42,kind='chat'}
assert(speakers==0)
for _,key in ipairs{'work','enabled','talk'} do
    m.busy=key
    features[key].set(m,true)
    assert(m.changed.key==key and m.changed.enabled)
    m.busy=nil
end
for _,bad in ipairs{false,{},'42',-1,1.5,2147483648} do
    m.delivered{speaker_id=bad,kind='chat'}
end
m.delivered(false)
m.delivered{speaker_id=42,kind='mutter'}
assert(speakers==0)
m.delivered{speaker_id=42,kind='chat'}
assert(speakers==1)
rt.fail=true
assert(not pcall(m.lost,slot,'other','preempted') and m.status().state=='held')
rt.fail=false
m.lost(slot,'other','preempted')
m.owner='other'
m.delivered{speaker_id=42,kind='chat'}
assert(speakers==1 and stops==1 and not bridge.acquire())
bridge.release()
assert(m.owner=='other' and m.status().state=='idle')
m.owner=nil
assert(bridge.acquire())
bridge.release()
assert(stops==1 and not m.owner)
assert(bridge.acquire())
m.lost(slot,nil,'cleared')
assert(stops==2 and not bridge.report().connected and not bridge.acquire())
m.owner='other'
bridge=assert(connect(true))
assert(not bridge.acquire())
m.stale=true
assert(bridge.report().state=='disconnected' and not bridge.acquire())
print('Actions cooperation, arbitration, speech filters and stale handle checks passed')
