-- The combined animation repository can use an external copy of the original
-- Walking test baselines without installing them in the native source tree.
local root, library, output, sampler, script_override, archive = ...
DWARF_WALKING_TEST_ROOT=root
if sampler=='' then sampler=nil end
if script_override=='' then script_override=nil end
package.path = library..'/lua/?.lua;'..library..'/lua/?/init.lua;'..package.path
-- Only enough module support for the unmodified bundled JSON encoder.
local modules = {}
function mkmodule(name)
    modules[name] = modules[name] or setmetatable({}, {__index=_G})
    return modules[name]
end
function defclass()
    return setmetatable({}, {__call=function(class, data)
        local value=setmetatable(data or {},{__index=class})
        if value.init then value:init(data or {}) end
        return value
    end})
end
dfhack={filesystem={isdir=function()return false end}}
assert(loadfile(root..'/tests/lua/regression.lua'))(script_override or root..'/scripts/dwarf-walking.lua', output, library, sampler, archive)
