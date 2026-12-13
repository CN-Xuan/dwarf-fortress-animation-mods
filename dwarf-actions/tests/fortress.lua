-- DFHack lua -f <this file> test-copy <phase>, on a disposable portable copy.
-- Install all four mods with default animation settings. Pause with citizens
-- visible. Run the phases in order with a few render frames between each.
-- Between start and check unpause for movement, then pause again.
-- Run conflict and recover from this same file, then verify dwarf-actions status.
local guard,phase=...
local root=dfhack.getDFPath():gsub('\\','/'):gsub('/+$','')
assert(guard=='test-copy' and dfhack.isSiteLoaded() and df.global.pause_state)
assert(root==dfhack.filesystem.getBaseDir():gsub('\\','/'):gsub('/+$',''))
assert(dfhack.getSavePath():find(root..'/save/QA_',1,true)==1,'Expected a portable QA copy')
local a,aw=reqscript('dwarf-actions'),reqscript('anvilweave')
local walk=reqscript('internal/dwarf-actions/walk-mode')
local standalone=reqscript('dwarf-walking')
local id,slot='dwarf_actions_playtest','dwarf.pose'
local m,p=phase~='recover' and aw.mod(id),aw.mod('action_probe')
local r=a.runtime
local q=a._qa
local function status()
    local ok,s=p:call(id,'status')
    assert(ok and s.version==r.version)
    return s
end
local function stopped()
    local n=reqscript('internal/dwarf-actions/renderer').native().status()
    assert(not n.active and not n.hooks_attached and not r.bridge)
    assert(not walk.current() and not dfhack.dwarf_actions_owns_walking)
end
local function running(mode)
    local s,n,w=status(),r.bridge.status(),standalone.get_status()
    assert(s.owner==id and s.state=='held' and s.mode==mode and s.walking==(mode=='walking'))
    assert(n.active and n.healthy and n.hooks_attached and not n.restart_required)
    assert(dfhack.dwarf_actions_owns_walking and not w.enabled)
    assert(not w.native or not w.native.active and not w.native.hooks_attached)
end
local function set(key,value)
    m:setEnabled(key,value)
    assert(m:enabled(key)==value and status()[key]==value)
    assert(require('json').decode_file(root..'/dfhack-config/dwarf-actions.json')[key]==value)
end
if phase=='controls' then
    running('walking')
    assert(not status().talk and p:call('dwarf_talk','status'))
    local view=aw.show('features',id)
    local f=view.subviews.manager.item.feature
    assert(f.owner==id)
    local old=m:enabled(f.key)
    view:onInput{SELECT=true}
    assert(m:enabled(f.key)~=old)
    view:onInput{SELECT=true}
    assert(m:enabled(f.key)==old)
    view:onInput{LEAVESCREEN=true}
    q={events=0}
    a._qa=q
    p:listen(id,'animation.changed','changes',function(e,from)
        assert(from==id and type(e.enabled)=='boolean')
        q.events=q.events+1
    end)
    set('work',false)
    dfhack.run_script('dwarf-actions','work','on')
    dfhack.run_script('dwarf-actions','work','on')
    assert(m:enabled('work') and q.events==2)
    set('enabled',false)
    stopped()
    assert(q.events==3 and not m:owns(slot))
    print('PASS: manager, persisted preferences, CLI deduplication and immediate stop')
elseif phase=='handoff' then
    stopped()
    local s=standalone.get_status()
    assert(s.enabled and s.native.hooks_attached and m:holder(slot)=='dwarf_step')
    set('enabled',true)
    print('PASS: independent Walking took over')
elseif phase=='claim' then
    running('walking')
    assert(p:claim(slot,30))
    stopped()
    assert(status().state=='waiting' and p:owns(slot))
    q.polls=walk.status().polls
    set('walk',false)
    stopped()
    print('PASS: synchronous teardown and deferred walk setting')
elseif phase=='release' then
    stopped()
    assert(walk.status().polls==q.polls)
    assert(p:release(slot) and m:owns(slot))
    print('PASS: polling suspended during preemption, ownership returned')
elseif phase=='clear' then
    running('vanilla')
    set('walk',true)
    m:clear()
    stopped()
    assert(not p:call(id,'status') and not a.cooperation_status().connected)
    print('PASS: resumed with new mode, cleared client detached renderer')
elseif phase=='reconnect' then
    stopped()
    assert(standalone.get_status().enabled)
    dfhack.run_script('dwarf-actions','anvilweave')
    dfhack.run_script('dwarf-actions','anvilweave')
    print('PASS: fallback after clear, requested two reconnects')
elseif phase=='speaker' then
    running('walking')
    set('work',false)
    set('combat',false)
    set('talk',true)
    local source=aw.mod('dwarf_talk')
    for _,u in ipairs(dfhack.units.getCitizens()) do
        a.speaker_gesture(u.id)
        if r.speaker then break end
    end
    local uid=assert(r.speaker,'Show a standing citizen').id
    r.speaker=nil
    source:emit('dialogue.delivered',{speaker_id=uid,kind='mutter'})
    assert(not r.speaker)
    source:emit('dialogue.delivered',{speaker_id=uid,kind='chat'})
    assert(r.speaker and r.speaker.id==uid)
    q.uid,q.before=uid,status().gestures
    r.speaker.tick=r.speaker.tick-31 -- sample peak pose without changing the game clock
    print('PASS: synthetic dialogue, mutter skipped, queued speaker '..uid)
elseif phase=='pose' then
    local w=r.bridge.work_status()
    assert(status().gestures==q.before+1 and w.poses==1)
    assert(w.rotated>0 and w.last_id==q.uid and math.abs(w.last_angle)>0)
    set('talk',false)
    assert(not r.speaker)
    print('PASS: native speaker pose '..w.last_angle..' degrees, cancelled on disable')
elseif phase=='start' then
    running('walking')
    assert(r.bridge.work_status().poses==0)
    set('work',true)
    set('combat',true)
    set('talk',true)
    local count=0
    for _,u in ipairs(dfhack.units.getCitizens()) do
        local ok,g=p:call(id,'gait',{id=u.id})
        assert(ok)
        if g then
            assert(g.id==u.id and g.style and g.generation==walk.status().generation)
            count=count+1
        end
    end
    assert(count>0)
    local s=walk.status()
    q.first,q.steps,q.messages,q.dialogues=s.changes,0,0,0
    q.rotated,q.gestures=r.bridge.status().rotated,status().gestures
    p:listen(id,'movement','steps',function(e,from)
        assert(from==id and e.generation==s.generation and e.count>0)
        q.steps=q.steps+e.count
        q.messages=q.messages+1
        assert(q.steps+q.first==e.total)
    end)
    p:listen('dwarf_talk','dialogue.delivered','chat',function() q.dialogues=q.dialogues+1 end)
    dfhack.timeout(120,'frames',function() q.frames=walk.status().polls-s.polls end)
    print('PASS: '..count..' gait reports, ready for unpause')
elseif phase=='check' then
    running('walking')
    assert(q.frames and math.abs(q.frames-120)<=1)
    assert(q.steps>0 and walk.status().changes==q.first+q.steps)
    local rotations=r.bridge.status().rotated-q.rotated
    assert(rotations>0)
    print(('PASS: %d polls/120 frames, %d changes, %d messages, %d rotations, %d live dialogues, %d live gestures')
        :format(q.frames,q.steps,q.messages,rotations,q.dialogues,status().gestures-q.gestures))
    set('talk',false)
    p:clear()
    a._qa=nil
elseif phase=='conflict' then
    running('walking')
    assert(aw.register(id,{version='0.1.0'}))
    stopped()
    dfhack.run_script('dwarf-actions','anvilweave')
    local s=a.cooperation_status()
    assert(s.state=='blocked' and s.error:find('duplicate ID',1,true))
    print('PASS: duplicate ID invalidated the client and blocked restart')
elseif phase=='recover' then
    stopped()
    assert(standalone.get_status().enabled)
    assert(aw.unregister(id))
    dfhack.run_script('dwarf-actions','anvilweave')
    assert(a.cooperation_status().connected)
    p:clear()
    print('PASS: removed test declaration and reconnected Actions')
else error('Unknown test phase') end
