-- Load only AW and standalone Walking in a fresh, paused portable QA copy.
-- Run this script with "test-copy". Never enable it from a normal save.
local guard=...
local function normalize(path) return path:gsub('\\','/'):gsub('/+$','') end
local root=normalize(dfhack.getDFPath())
assert(guard=='test-copy' and dfhack.isSiteLoaded() and df.global.pause_state)
assert(root==normalize(dfhack.filesystem.getBaseDir()))
assert(normalize(dfhack.getSavePath()):find(root..'/save/QA_',1,true)==1)
assert(not dfhack.dwarf_actions_owns_walking,'Standalone test only')
local aw=reqscript('anvilweave')
assert(aw.probe{profile='smooth-movement'}.ok)
local native=aw.probe{profile='unit-renderer-v1'}.ok
local component=aw.components()['unit-renderer-v1']
assert(not native or not component.abi or component.abi.walking~='0.2.15',
    'Expected a command-only host or an incompatible renderer ABI')
local w=reqscript('dwarf-walking')
local id,slot='dwarf_step','dwarf.smooth_movement'
local m,peer=aw.mod(id),aw.mod('walking_test')
local function running()
    local s=w.get_status()
    assert(s.version=='0.2.16' and s.enabled and s.supported and not s.error,s.error or s.compatibility_error)
    assert(s.renderer_mode=='smooth_movement' and not s.native and not s.native_path)
    assert(m:owns(slot) and not m:owns('dwarf.pose'))
    assert(m:canUse('smooth_movement') and m:canUse('native_gait')==native)
    local ok,r=peer:call(id,'status')
    assert(ok and r.renderer_mode==s.renderer_mode and r.active)
    local base=assert(aw.smoothMovement())
    assert(base.enabled and base.flip==s.directional_facing and base.zlevel==s.lower)
    return s.base_prior
end
local function restored(prior)
    local current=assert(aw.smoothMovement())
    assert(not w.isEnabled() and current.enabled==prior.enabled and current.flip==prior.flip
        and current.zlevel==prior.zlevel,'Original smooth-movement settings were not restored')
end
local prior=running()
assert(not w.set_angle(5) and not w.set_duration(175) and not w.set_creatures(true))
for _,key in ipairs{'facing','lower'} do
    local old=m:enabled(key)
    m:setEnabled(key,not old)
    running()
    m:setEnabled(key,old)
    running()
end
assert(peer:claim(slot,99))
restored(prior)
assert(peer:release(slot))
-- Reconnect synchronously while the game is paused.
m:clear()
assert(not peer:holder(slot))
dfhack.run_script('dwarf-walking','anvilweave')
m=aw.mod(id)
prior=running()
m:clear()
restored(prior)
dfhack.run_script('dwarf-walking','anvilweave')
m=aw.mod(id)
running()
print('PASS '..dfhack.getDFHackVersion()..' Walking basic movement, settings, handoff, restoration and reconnect')
