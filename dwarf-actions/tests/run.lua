-- From the animation repository root: lua dwarf-actions/tests/run.lua
local root=... or 'dwarf-actions'
local suites={'activity','anvilweave','breathing','combat','four_hits','renderer',
    'speed_only','state','swing_cache','viewport','walk_mode','workshop'}
for _,name in ipairs(suites) do
    assert(loadfile(root..'/tests/'..name..'_test.lua'))(root)
end
print(('PASS: %d Actions offline suites'):format(#suites))
