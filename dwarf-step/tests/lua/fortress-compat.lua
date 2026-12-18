-- Load the portable QA_panels fixture paused with AW and standalone Walking.
local guard,phase=...
local root=dfhack.getDFPath():gsub('\\','/'):gsub('/+$','')
assert(guard=='test-copy' and dfhack.isSiteLoaded() and df.global.pause_state)
assert(root==dfhack.filesystem.getBaseDir():gsub('\\','/'):gsub('/+$',''))
assert(dfhack.getSavePath():gsub('\\','/')==root..'/save/QA_panels')
local release=dfhack.getDFHackVersion()
assert(not dfhack.dwarf_actions_owns_walking)
local aw=reqscript('anvilweave')
local component=aw.components()['unit-renderer-v1']
assert(aw.probe{profile='unit-renderer-v1'}.ok and component.abi and component.abi.walking=='0.2.15',
    'A verified matching renderer is required. Use fortress-basic.lua for a command-only host.')
local w=reqscript('dwarf-walking')
local id,slot='dwarf_step','dwarf.smooth_movement'
local m,peer=aw.mod(id),aw.mod('walking_test')
local function running()
    local s=w.get_status()
    assert(s.enabled and s.supported and s.native and s.native_path and not s.error)
    assert(s.native.active and s.native.healthy and s.native.hooks_attached)
    assert(s.renderer_mode=='native_gait' and m:owns(slot) and m:owns('dwarf.pose'))
    local ok,snapshot=peer:call(id,'status')
    assert(ok and snapshot.renderer_mode==s.renderer_mode and snapshot.active)
    return s
end
local function base()
    local text,rc=dfhack.run_command_silent('smooth-movement')
    assert(rc==0)
    return text:find('smooth-movement: enabled',1,true)~=nil,
        text:find('sprite flipping: on',1,true)~=nil,text:find('lower z-level animation: on',1,true)~=nil
end
if phase=='claim' then
    local s=running()
    local r=aw.compatibility(id,release)
    assert(r.ready==1 and r.unavailable==0 and #r.changes==0)
    assert(m:canUse('native_gait') and m:canUse('smooth_movement'))
    assert(w.set_angle(s.angle) and w.set_duration(s.duration_ms))
    for _,key in ipairs{'facing','lower','creatures'} do
        local old=m:enabled(key)
        m:setEnabled(key,not old)
        local on,flip,z=base()
        assert(on and flip==m:enabled('facing') and not z and m:enabled(key)~=old)
        m:setEnabled(key,old)
    end
    local prior=s.base_prior
    assert(peer:claim(slot,99))
    assert(not w.get_status().enabled and not w.get_status().native.hooks_attached)
    assert(not m:owns('dwarf.pose'))
    local on,flip,z=base()
    assert(on==prior.enabled and flip==prior.flip and z==prior.zlevel)
    assert(peer:release(slot))
    print('PASS '..release..' AW native controls, preemption and base restoration')
elseif phase=='check' then
    local s=running()
    assert(s.polls>0)
    m:clear()
    assert(not w.get_status().enabled and not peer:holder(slot))
    dfhack.run_script('dwarf-walking','anvilweave')
    running()
    print('PASS '..release..' native gait reclaimed, clear and reconnect')
else error('Expected claim or check') end
