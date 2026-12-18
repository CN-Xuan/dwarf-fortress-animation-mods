-- Optional offline integration from the animation repository root.
-- lua dwarf-actions/tests/aw_profiles.lua ../anvilweave/mod/anvilweave/scripts_modinstalled
-- Use the real AW registry, host profiles, plugin parser and client with a
-- simulated component report. No native module, DF process or save is used.
local root=assert(...,'Expected AW scripts_modinstalled path'):gsub('\\','/'):gsub('/+$','')
local function run(game,release,abi,plugin,upgrade,expect)
    local loaded=false
    local function ready() return loaded end
    local listing='Name State Cmds Enabled\n'..(plugin and 'smooth-movement loaded 1 disabled\n' or '')
    local status='smooth-movement: enabled\nsprite flipping: off\nlower z-level animation: on\n'
    local api={onStateChange={},isMapLoaded=ready,isSiteLoaded=ready,world={isFortressMode=ready},
        getDFVersion=function() return 'v0.'..game..' win64 STEAM' end,
        getDFHackVersion=function() return release end,getOSType=function() return 'windows' end,
        findScript=function(name) if name=='anvilweave' then return root..'/anvilweave.lua' end end,
        run_command_silent=function(cmd,...)
            assert(select('#',...)==0,'a read must not alter plugin state')
            if cmd=='smooth-movement' then return status,0 end
            assert(cmd=='plug')
            return listing,0
        end,
        persistent={getSiteData=function(_,d) return d end},printerr=function() end}
    local env=setmetatable({dfhack=api,SC_MAP_LOADED=1,SC_MAP_UNLOADED=2,
        SC_WORLD_UNLOADED=3,SC_PAUSED=4,SC_UNPAUSED=5,
        df={global={enabler={renderer={_type='renderer_2d'}},world={frame_counter=0}}},
        io={open=function(p,mode)
            if mode=='rb' and p==root..'/internal/anvilweave/unit-renderer-v1/dwarf-actions-renderer.dll' then
                return {close=function() end}
            end
        end},package={loadlib=function() error('unexpected loadlib') end}}, {__index=_G})
    local function read(file)
        local m=setmetatable({dfhack_flags={module=true}},{__index=env})
        assert(loadfile(file,'t',m))()
        return m
    end
    local modules={}
    function env.reqscript(name)
        if modules[name] then return modules[name] end
        local file=name=='internal/dwarf-actions/animation-events'
            and 'dwarf-step/scripts/animation-events.lua' or root..'/'..name..'.lua'
        local m=read(file)
        if name=='internal/anvilweave/components' then
            local old=m.status
            m.status=function(key)
                if key=='unit-renderer-v1' then return 'verified' end
                return old(key)
            end
            m.report=function() return {['unit-renderer-v1']={state='verified',abi={actions=abi}}} end
        elseif upgrade and name=='internal/anvilweave/host-policies' then
            local old=m.list
            m.list=function()
                local p=old()
                local rule={platform='windows',df=game,releases={release}}
                for _,key in ipairs{'smooth-movement','unit-renderer-v1'} do table.insert(p[key],rule) end
                return p
            end
        end
        modules[name]=m
        return m
    end
    local aw=env.reqscript('anvilweave')
    local r=read('dwarf-actions/standalone/renderer.lua')
    local bridge=read('dwarf-actions/shared/anvilweave.lua')
    local host={runtime={enabled=true,settings={walk=true,work=true,combat=true,talk=false}}}
    local walk={bind=function()end,get_gait=function()end}
    assert(select(2,bridge.connect(host,'0.8.3',walk,false))=='waiting_for_fortress')
    loaded=true
    api.onStateChange.anvilweave(1)
    -- A release can move from smooth-only to native through AW alone.
    if expect==nil then expect=aw.probe{profile='unit-renderer-v1'}.ok end
    local available,why=r.supported()
    host.runtime.host_error=why
    assert(available==expect,why)
    local link,state=bridge.connect(host,'0.8.3',walk,true)
    assert((link~=nil)==expect and (link or state=='speed_only'),state)
    if available then
        local base=r.readMovement()
        assert(base.enabled and not base.flip and base.zlevel)
        status='smooth-movement: disabled\n'
        assert(not pcall(r.readMovement),'incomplete host status must block writes')
    end
    assert(not next(aw.claims()))
    print('PASS Actions client / AW',aw.VERSION,game,release,abi,plugin,link and 'ready' or state)
end
run('53.17','53.17-r1','0.8.2',true,false,true)
run('53.17','53.17-r2','0.8.2',true,false,true)
run('53.17','53.17-r2','0.8.1',true,false,false)
run('53.17','53.17-r2','0.8.2',false,false,false)
run('53.18','53.18-r1','0.8.2',true,false,nil)
run('99.99','99.99-r1','0.8.2',true,false,false)
run('99.99','99.99-r1','0.8.2',true,true,true)
