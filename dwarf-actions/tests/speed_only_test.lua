-- Offline overlay + command test. No installed mod, game files or live commands.
local root=... or 'dwarf-actions'
local g={enabler={fps=72},cur_year=1,cur_year_tick=0}
local loaded=true
local api={onStateChange={},world={isFortressMode=function() return true end},
    getConfigPath=function() return '/test' end,filesystem={exists=function() return false end},
    isMapLoaded=function() return loaded end,findScript=function() return nil end,
    getOSType=function() return 'windows' end,screen={inGraphicsMode=function() return false end}}
local fps_changes=0
function api.run_command_silent(cmd,v)
    assert(cmd=='setfps','unexpected plugin access: '..cmd)
    g.enabler.fps=assert(tonumber(v))
    fps_changes=fps_changes+1
    return '',0
end
local e=setmetatable({dfhack=api,df={global=g},dfhack_flags={module=true},
    SC_MAP_UNLOADED=1,SC_WORLD_UNLOADED=2,SC_MAP_LOADED=3,
    defclass=function(_,base) return setmetatable({ATTRS=function() end},{__index=base}) end,
    require=function(name)
        if name=='gui' then return {paint_frame=function()end,mkdims_wh=function()end} end
        if name=='plugins.eventful' then error('eventful unavailable') end
        return {}
    end},{__index=_G})
local modules={}
local function load(name,path)
    local env=setmetatable({},{__index=e})
    assert(loadfile(root..'/'..path,'t',env))()
    modules[name]=env
    return env
end
function e.reqscript(path)
    local name=assert(path:match('^internal/dwarf%-actions/(.+)$'))
    return modules[name] or {}
end
local speed=load('speed','shared/speed.lua')
local renderer=load('renderer','standalone/renderer.lua')
load('anvilweave','shared/anvilweave.lua')
local function noop() end
modules['walk-mode']={supported=renderer.supported,initialize=noop,bind=noop,stop=noop}
local actions=assert(loadfile(root..'/shared/dwarf-actions.lua','t',e))
actions()
assert(e.runtime.host_error and e.runtime.aw_state=='missing' and not e.runtime.cooperation)
e.Whole:onRenderFrame()
assert(not e.runtime.error and not e.runtime.bridge and not api.dwarf_actions_owns_walking)
local controls=e.Controls
local x,labels=0,{}
function controls:getMousePos() return x end
local dc={fill=noop,seek=function(self) return self end,string=function(_,v) labels[#labels+1]=v end}
controls:onRenderBody(dc)
assert(table.concat(labels,',')=='0.3x,0.5x,1x,2x,RST')
for _,pair in ipairs{{0,30},{6,50},{12,100},{16,200},{21,72}} do
    x=pair[1]
    assert(controls:onInput{_MOUSE_L=true} and g.enabler.fps==pair[2])
end
assert(fps_changes==5 and not api.dwarf_actions_owns_walking)
assert(not speed.set_speed('bad') and g.enabler.fps==72)
assert(speed.set_speed('2x'))
g.enabler.fps=91 -- an external change must survive reset and unload
assert(speed.set_speed('reset') and g.enabler.fps==91)
assert(speed.set_speed('1x'))
api.onStateChange['dwarf-actions-speed'](e.SC_MAP_UNLOADED)
api.onStateChange['dwarf-actions-whole'](e.SC_MAP_UNLOADED)
assert(g.enabler.fps==91)
g.enabler.fps=0
assert(speed.set_speed('0.5x') and speed.set_speed('reset') and g.enabler.fps==0)
loaded=false
assert(not speed.set_speed('2x') and g.enabler.fps==0)
print('PASS: no AW or eventful, speed-only toolbar, reset, external cap, unload and uncapped restoration')
