-- Paused, disposable QA_* copies only. Verifies the speed-only mode.
-- assert(loadfile('.../tests/fortress_speed.lua'))('test-copy')
local guard=...
local function norm(p) return p:gsub('\\','/'):gsub('/+$','') end
local root=norm(dfhack.getDFPath())
assert(guard=='test-copy' and dfhack.isSiteLoaded() and dfhack.world.isFortressMode())
assert(df.global.pause_state and root==norm(dfhack.filesystem.getBaseDir()))
local save=norm(dfhack.getSavePath())
assert(save:sub(1,#root+6)==root..'/save/' and save:sub(#root+7):match('^QA_[%w_-]+$'))
local a=reqscript('dwarf-actions')
local s=reqscript('internal/dwarf-actions/speed')
local walk=reqscript('internal/dwarf-actions/walk-mode')
local rt=a.runtime
assert(rt.version=='0.8.3' and rt.host_error and not rt.error)
local renderer=reqscript('internal/dwarf-actions/renderer')
assert(not renderer.supported() and not renderer.path())
local function inactive()
    assert(not rt.bridge and not rt.cooperation and not dfhack.dwarf_actions_owns_walking)
    assert(not walk.current() and not walk.status().active)
    assert(a.Controls:walk_mode()=='speed_only')
end
inactive()
assert(not s.session.applied_cap,'Use a fresh QA session')
local cap,tick=df.global.enabler.fps,df.global.world.frame_counter
local ok,why=xpcall(function()
    for _,entry in ipairs{{'0.3x',30},{'0.5x',50},{'1x',100},{'2x',200}} do
        assert(s.set_speed(entry[1]))
        assert(df.global.enabler.fps==entry[2])
        inactive()
    end
end,debug.traceback)
assert(s.set_speed('reset'))
assert(df.global.enabler.fps==cap and df.global.pause_state and df.global.world.frame_counter==tick)
assert(ok,why)
print('PASS Actions speed only',rt.version,rt.aw_state,cap,'restored, no animation ownership',rt.host_error)
