-- Private QA copies only. Reload a fresh paused fortress after the test.
-- Run "test-copy claim", then "test-copy release", then "test-copy start".
-- Unpause until enough walking is visible, pause and run "test-copy check".
local guard, phase = ...
local root=dfhack.getDFPath():gsub('\\','/'):gsub('/+$','')
assert(guard=='test-copy' and dfhack.isSiteLoaded() and df.global.pause_state)
assert(root==dfhack.filesystem.getBaseDir():gsub('\\','/'):gsub('/+$',''))
assert(dfhack.getSavePath():find(root..'/save/QA_',1,true)==1,'Expected a portable QA copy')
local w, aw = reqscript('dwarf-walking'), reqscript('anvilweave')
local id, resource = 'dwarf_step', 'dwarf.pose'
local m, probe = aw.mod(id), aw.mod('walking_test')
local function status()
    local ok, s = probe:call(id,'status')
    assert(ok and s.version==w.get_status().version, 'Status unavailable')
    return s
end
local function running()
    local s = w.get_status()
    local n = s.native
    assert(s.enabled and n.active and n.healthy and n.hooks_attached and not n.restart_required)
    assert(m:owns(resource) and status().active and s.anvilweave.scheduled)
    return s
end
local function stopped()
    local s = w.get_status()
    assert(not s.enabled and (not s.native or not s.native.active and not s.native.hooks_attached))
    return s
end
if phase=='claim' then
    local s = running()
    assert(s.preferred_enabled and s.snapshot_units>0, 'Show walking residents')
    local view = aw.show('features',id)
    local item = view.subviews.manager.item.feature
    assert(item.owner==id)
    local initial = m:enabled(item.key)
    view:onInput{SELECT=true}
    assert(m:enabled(item.key)~=initial)
    view:onInput{SELECT=true}
    assert(m:enabled(item.key)==initial)
    view:onInput{LEAVESCREEN=true}
    for _,key in ipairs{'facing','creatures','lower','enabled'} do
        local old=m:enabled(key)
        m:setEnabled(key,not old)
        assert(require('json').decode_file(root..'/dfhack-config/dwarf-step.json')[key]~=old)
        if key=='enabled' then stopped(); assert(not m:holder(resource)) end
        m:setEnabled(key,old)
    end
    running()
    assert(probe:claim(resource,20))
    local paused=stopped() -- in the claim's own frame, before another render
    assert(paused.preferred_enabled and paused.anvilweave.state=='waiting')
    assert(not status().active and status().owner=='walking_test')
    w._qa={polls=paused.polls}
    print('PASS: four persisted settings, synchronous release of native Walking')
elseif phase=='release' then
    assert(probe:owns(resource) and stopped().polls==w._qa.polls,'Polling continued while waiting')
    assert(probe:release(resource) and m:owns(resource))
    print('PASS: waiter remained idle, priority returned to Walking')
elseif phase=='start' then
    running()
    m:clear()
    assert(not stopped().anvilweave.connected and not probe:call(id,'status'))
    assert(not probe:holder(resource))
    dfhack.run_script('dwarf-walking','anvilweave')
    dfhack.run_script('dwarf-walking','anvilweave')
    local s=running()
    local visible=0
    for uid,u in pairs(w.runtime.units) do
        if u.visible_gait then
            local ok,gait=probe:call(id,'gait',{id=uid})
            assert(ok and gait.id==uid and gait.step==u.step and gait.style)
            visible=visible+1
        end
    end
    assert(visible==s.snapshot_units and visible>0)
    local q={generation=s.generation, first=s.movement_changes, steps=0, messages=0,
        rotated=s.native.rotated, positive=s.native.rotated_positive, negative=s.native.rotated_negative}
    w._qa=q
    probe:listen(id,'movement','count',function(data, sender)
        assert(sender==id and data.generation==q.generation and data.count>0)
        q.steps=q.steps+data.count
        assert(q.steps+q.first==data.total,'Lost or duplicate movement')
        q.messages=q.messages+1
    end)
    dfhack.timeout(120,'frames',function() q.frames=w.runtime.polls-s.polls end)
    print(('PASS: clear, reconnect and %d gait reports. Unpause for movement.'):format(visible))
elseif phase=='check' then
    local s=running()
    local q,n=assert(w._qa),s.native
    assert(q.frames and math.abs(q.frames-120)<=1, 'Expected one poll per frame')
    assert(q.steps>0 and q.first+q.steps==s.movement_changes and s.generation==q.generation)
    assert(n.rotated>q.rotated and n.rotated_positive>q.positive and n.rotated_negative>q.negative)
    assert(probe:unlisten(id,'movement','count'))
    print(('PASS: %d polls/120 frames, %d changes in %d messages, %d native rotations'):format(
        q.frames,q.steps,q.messages,n.rotated-q.rotated))
    w._qa=nil
else error('Expected claim, release, start or check') end
