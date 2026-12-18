-- Use fresh portable QA_* saves only. Run once per phase, leaving frames
-- between calls. Modes: 'basic', or 'walking', 'vanilla', 'restored'.
local guard,phase=...
local function norm(path) return path:gsub('\\','/'):gsub('/+$','') end
local root=norm(dfhack.getDFPath())
assert(guard=='test-copy' and dfhack.isSiteLoaded() and dfhack.world.isFortressMode())
assert(df.global.pause_state and root==norm(dfhack.filesystem.getBaseDir()))
local save=norm(dfhack.getSavePath())
assert(save:sub(1,#root+6)==root..'/save/' and save:sub(#root+7):match('^QA_[%w_-]+$'))
local aw=reqscript('anvilweave')
local action=reqscript('dwarf-actions')
local step=reqscript('dwarf-walking')
local mode=reqscript('internal/dwarf-actions/walk-mode')
local a=aw.mod('dwarf_actions_playtest')
local w=aw.mod('dwarf_step')
local rt=action.runtime
local s=step.get_status()
assert(not rt.error and not s.error)
local motion,pose='dwarf.smooth_movement','dwarf.pose'
if phase=='basic' then
    assert(not aw.probe{profile='unit-renderer-v1'}.ok)
    assert(rt.aw_state=='speed_only' and not rt.bridge and not dfhack.dwarf_actions_owns_walking)
    assert(step.isEnabled() and s.renderer_mode=='smooth_movement' and not s.native_path)
    assert(w:owns(motion) and not w:owns(pose) and not a:owns(motion) and not a:owns(pose))
else
    assert(phase=='walking' or phase=='vanilla' or phase=='restored')
    local c=aw.components()['unit-renderer-v1']
    assert(c.state=='verified' and c.abi.actions=='0.8.2' and c.abi.walking=='0.2.15')
    assert(aw.probe{profile='unit-renderer-v1'}.ok and aw.probe{profile='smooth-movement'}.ok)
    assert(dfhack.dwarf_actions_owns_walking and not step.isEnabled())
    assert(not s.native or not (s.native.active or s.native.hooks_attached))
    assert(a:owns(motion) and a:owns(pose) and not w:owns(motion) and not w:owns(pose))
    assert(mode.current()==(phase=='vanilla' and 'vanilla' or 'walking'))
    local b=rt.bridge.status()
    assert(b.version==c.abi.actions and b.active and b.healthy and b.hooks_attached and b.render_calls>0)
    if phase~='restored' then assert(action.change_setting('walk',phase=='vanilla')) end
end
print('PASS exclusive movement and pose ownership',phase,df.global.world.frame_counter)
