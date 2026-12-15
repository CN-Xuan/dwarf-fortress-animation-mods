-- Run with Lua 5.3 from the repository root, or pass the dwarf-actions path.
local root = ... or 'dwarf-actions'
local function scenario(old)
    local owner = old and 'legacy'
    local native, renderer = {}, {}
    function renderer.supported() return true end
    local api = {findScript=function(name)
        if name=='dwarf-actions' or old then return '/mods/'..name..'.lua' end
    end}
    if old then
        old.runtime={native={},active=true}
        old.shutdown=function()
            assert(owner=='legacy')
            owner=nil
            old.runtime.active=false
            return true
        end
    end
    local function occupy(name)
        assert(not owner,'two renderers active')
        owner=name
    end
    function renderer.start(_,version)
        assert(version=='test')
        if renderer.fail then return nil,'DF start failed' end
        occupy('vanilla')
        return {native=native}
    end
    function renderer.stop() if owner=='vanilla' then owner=nil end end
    function renderer.native() return native end
    function renderer.update() assert(owner=='vanilla') end
    local env = setmetatable({dfhack=api}, {__index=_G})
    function env.reqscript(name)
        if name=='internal/dwarf-actions/renderer' then return renderer end
        assert(name=='dwarf-walking' and api.dwarf_actions_owns_walking and old)
        return old
    end
    function env.loadfile(path,_,gait)
        assert(path=='/mods/internal/dwarf-actions/walking.lua')
        return function(host)
            assert(host.renderer==renderer)
            gait.runtime={version=host.version,native=native,generation=0}
            function gait.enable_step()
                occupy('walking')
                gait.runtime.active=true
                gait.runtime.generation=gait.runtime.generation+1
                return true
            end
            function gait.shutdown()
                assert(owner=='walking')
                owner=nil
                gait.runtime.active=false
                return true
            end
        end
    end
    assert(loadfile(root..'/shared/walk-mode.lua','t',env))()
    env.initialize('test')
    renderer.supported=function() return false,'unsupported host' end
    assert(not env.acquire(1,true) and not env.switch(1,false))
    assert(not api.dwarf_actions_owns_walking and owner==(old and 'legacy'))
    renderer.supported=function() return true end
    local instance,generation=env.acquire(1,true)
    if old and not old.ACTIONS_HANDOFF then
        assert(not instance and owner=='legacy')
        env.stop()
        assert(not api.dwarf_actions_owns_walking and owner=='legacy')
        return
    end
    assert(instance==native and generation==1 and owner=='walking')
    assert(env.acquire(2,true)==native)
    renderer.fail=true
    local ok,why=env.switch(3,false)
    assert(not ok and why=='DF start failed' and owner=='walking')
    renderer.fail=false
    assert(env.switch(4,false))
    assert(env.current()=='vanilla' and env.acquire(5,false)==native)
    assert(env.switch(6,true))
    assert(env.current()=='walking' and owner=='walking')
    env.stop()
    env.stop()
    assert(not owner and not api.dwarf_actions_owns_walking)
end
scenario()
scenario({ACTIONS_HANDOFF=1})
scenario({})
print('PASS: single renderer, legacy handoff, failed switch rollback and cleanup')
