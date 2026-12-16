-- Exercise the integrated walking sampler with DFHack's inclusive box bounds.
local root=... or 'dwarf-actions'
local function unit(id,x,y,z)
    return {id=id,pos={x=x,y=y,z=z},race=0,flags1={},flags2={}}
end
local units={unit(1,5,12,10),unit(2,12,12,9),unit(3,13,12,2),
    unit(4,81,81,10),unit(5,14,12,11),unit(6,34,12,10)}
local selected={}
local function query(x0,y0,z0,x1,y1,z1)
    selected={}
    for _,u in ipairs(units) do
        local p=u.pos
        if p.x>=x0 and p.x<=x1 and p.y>=y0 and p.y<=y1 and p.z>=z0 and p.z<=z1 then
            selected[#selected+1]=u
        end
    end
    return selected
end
local gps={main_viewport={dim_x=20,dim_y=15},_field=function() return 1 end,
    lower_viewport={[7]={flag={active=true},dim_x=20,dim_y=15}}}
local g={window_x=10,window_y=10,window_z=10,gps=gps,world={units={active=units},
    raws={creatures={all={[0]={creature_id='DWARF'}}}}}}
local env=setmetatable({
    df={global=g,sizeof=function() return 8,1 end,tiletype_shape={STAIR_UP=1,STAIR_DOWN=2},
        tiletype={attrs={{shape=1},{shape=2}}}},
    dfhack={getDFPath=function() return '.' end,getTickCount=function() return 100 end,
        maps={getTileType=function(p) return p.z==9 and 1 or 2 end},
        units={isActive=function() return true end,isCitizen=function() return true end,
            getUnitsInBox=query}},
    preferences={lower=true,creatures=false},require=function() return {} end
},{__index=_G})
assert(loadfile(root..'/../dwarf-step/scripts/dwarf-walking.lua','t',env)){version='qa',renderer={}}
local main,lower
env.runtime.native={lower_steps=true,occupancy_snapshot=true,work_snapshot_version=1,
    snapshot=function(rows,_,_,_,_,_,_,...)
        main=rows
        lower=select(8,...)
        return true
    end}
env.update_snapshot()
assert(#selected==5 and not env.runtime.units[4] and env.runtime.units[5])
units[1].pos.x=6
units[6].pos.x=33
units[2].pos.z=10
units[3].pos.x=14
env.update_snapshot()
assert(main:find('1 -4 2 -1 0\n',1,true) and main:find('6 23 2 -1 0\n',1,true))
assert(env.runtime.units[2].floor_step.stair==1)
assert(lower=='3 4 2 -1 0 0 100 -1 0 2\n')
g.window_x=75
g.window_y=75
env.update_snapshot()
assert(#selected==1 and main=='4 6 6 1 0\n' and not lower)
assert(not env.runtime.units[1] and not env.runtime.units[2])
print('PASS: camera pan, offscreen filtering, edge steps, stairs and eighth lower floor')
