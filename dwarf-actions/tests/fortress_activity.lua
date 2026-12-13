-- Disposable paused copy only. Allow several render frames between phases.
-- With both animation mods and AnvilWeave 1.2, run test-copy block, release,
-- loss, walking, return, active, check. This toggles Actions in the QA copy.
local guard,phase=...
local root=dfhack.getDFPath():gsub('\\','/'):gsub('/+$','')
assert(guard=='test-copy' and dfhack.isSiteLoaded() and df.global.pause_state)
assert(root==dfhack.filesystem.getBaseDir():gsub('\\','/'):gsub('/+$',''))
assert(dfhack.getSavePath():find(root..'/save/QA_',1,true)==1)
local aw=reqscript('anvilweave')
local a,w=reqscript('dwarf-actions'),reqscript('dwarf-walking')
local actions,walking,probe=aw.mod('dwarf_actions_playtest'),aw.mod('dwarf_step'),aw.mod('animation_check')
local pair={'dwarf.pose','dwarf.smooth_movement'}
local function listening(m,name) return m:isListening(name,'animation') end
local function active()
    local r=a.runtime
    local s=a.cooperation_status()
    assert(s.behavior=='active' and s.state=='held' and actions:ownsMany(pair))
    assert(s.owner==actions.id and s.smooth_owner==s.owner and not w.runtime.active)
    assert(r.bridge and r.bridge.status().hooks_attached and not r.error)
    assert(listening(actions,'unit.move.turn') and listening(actions,'unit.work.start'))
    assert(listening(actions,'unit.eat.start') and listening(actions,'unit.rest.stop'))
    assert(not listening(walking,'unit.move.step'))
end
local function solo()
    assert(w.runtime.active and w.get_status().native.hooks_attached and not a.runtime.bridge)
    assert(walking:ownsMany(pair) and not listening(actions,'unit.move.step'))
    assert(listening(walking,'unit.move.step') and not listening(walking,'unit.eat.start'))
end
local function standby()
    assert(not a.runtime.bridge and not w.runtime.active)
    assert(not listening(actions,'unit.move.step') and not listening(walking,'unit.move.step'))
    assert(probe:owns(pair[2]) and not probe:holder(pair[1]))
end
if phase=='block' then
    active()
    assert(probe:claim(pair[2],30))
    standby()
elseif phase=='release' then
    standby()
    assert(probe:claim(pair[1],1),'waiting group reserved a free member')
    assert(probe:release(pair[1]) and probe:release(pair[2]))
    assert(actions:ownsMany(pair))
elseif phase=='loss' then
    active()
    assert(actions:off('unit.eat.start','animation'))
    assert(a.cooperation_status().behavior=='unavailable' and not listening(actions,'unit.move.step'))
    assert(a.runtime.bridge.status().active and actions:ownsMany(pair))
    dfhack.run_script('dwarf-actions','anvilweave')
    active()
    actions:setEnabled('enabled',false)
elseif phase=='walking' then
    solo()
    assert(walking:off('unit.move.turn','animation'))
    assert(w.get_status().anvilweave.behavior=='unavailable' and walking:ownsMany(pair))
    dfhack.run_script('dwarf-walking','anvilweave')
    solo()
    assert(probe:claim(pair[2],30))
    standby()
elseif phase=='return' then
    standby()
    assert(probe:release(pair[2]) and walking:ownsMany(pair))
elseif phase=='active' then
    solo()
    actions:setEnabled('enabled',true)
    probe:clear()
elseif phase=='check' then active()
else error('unknown phase') end
print('PASS: animation group '..phase)
