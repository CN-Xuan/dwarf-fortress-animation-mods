-- Alternating whole-sprite inclination for walking creatures.
--@ module = true
--@ enable = true
--[====[
dwarf-walking
=============
Tags: fort | interface

Dwarf Walking makes walking dwarves lean alternately left and right between tiles.

Usage: dwarf-walking on|off|status|diagnose|anvilweave|angle <0..14>|duration <100..300>|facing on|off|creatures on|off|lower on|off|self-test

The creatures option gives upright humanoids the dwarf gait,
with reduced lean for taller humanoids. Cats and dogs use a small hop.
The option defaults to on and can be turned off independently.

Walking creatures also move on visible lower levels and when they arrive on
the displayed floor via a ramp or connected stairs. Other creatures move
smoothly without a lean or hop. The lower option defaults to on and can be
toggled independently.

Native gait requires Windows x64, DF 53.17, DFHack 53.17-r1 or 53.17-r2
and the corresponding smooth-movement build. AnvilWeave is optional.
On a later build approved by AnvilWeave's smooth-movement profile only
smooth movement, facing and lower floors are available. Restart DF after
installing, updating or removing this native mod.
]====]

-- The Actions package loads this file in a private environment. Only the
-- standalone command registers map callbacks and starts itself.
local host=...
if type(host)~='table' or not host.renderer then host=nil end
local VERSION = host and host.version or '0.2.15'
ACTIONS_HANDOFF = 1
local FLOOR_STEP_SNAPSHOT_MS = 400
local SMOOTH_GAIT = 3

local function tile_shape(x, y, z)
    local tile = dfhack.maps.getTileType{x=x,y=y,z=z}
    local attrs = tile and df.tiletype.attrs[tile]
    return attrs and attrs.shape
end

local function is_ramp_step(old, x, y, z)
    local lx,ly,lz,hx,hy
    if z>old.z then lx,ly,lz,hx,hy=old.x,old.y,old.z,x,y
    else lx,ly,lz,hx,hy=x,y,z,old.x,old.y end
    local shape=df.tiletype_shape
    return tile_shape(lx,ly,lz)==shape.RAMP and tile_shape(lx,ly,lz+1)==shape.RAMP_TOP
        and tile_shape(hx,hy,lz+1)==shape.FLOOR
end

local function is_stair_step(x, y, lower_z)
    local shape=df.tiletype_shape
    local lower=tile_shape(x,y,lower_z)
    if lower~=shape.STAIR_UP and lower~=shape.STAIR_UPDOWN then return false end
    local upper=tile_shape(x,y,lower_z+1)
    return upper==shape.STAIR_DOWN or upper==shape.STAIR_UPDOWN
end
local function dwarf_reference_length(raws)
    for _,raw in ipairs(raws) do
        if raw.creature_id=='DWARF' and raw.caste then
            for _,caste in ipairs(raw.caste) do
                local size=caste.misc.adult_size
                if size>0 then return math.floor((size*10000)^(1/3)) end
            end
        end
    end
    return 843 -- Vanilla adult dwarf's base body length.
end

local function humanoid_body(unit)
    local plan=unit.body and unit.body.body_plan
    if not plan then return false end
    local feet,hands,head,upper,lower=0,0,false,false,false
    for _,part in ipairs(plan.body_parts) do
        local f=part.flags
        if f.STANCE then feet=feet+1 end
        if f.GRASP then hands=hands+1 end
        head=head or f.HEAD
        upper=upper or f.UPPERBODY
        lower=lower or f.LOWERBODY
    end
    return feet==2 and hands>=2 and head and upper and lower or false
end

local function humanoid_lean_percent(unit,dwarf_length)
    local size=unit.body and unit.body.size_info
    local length=size and size.length_base
    if not length or length<=dwarf_length then return 100 end
    -- Reduce rotation progressively with height, with a floor so very
    -- large sprites still lean. Dwarves and small humanoids use full lean.
    return math.max(45,math.min(99,math.floor(100*(dwarf_length/length)^2+0.5)))
end
local repeat_util = require('repeat-util')
local json = require('json')
local KEY = host and 'dwarf-actions/steps' or 'dwarf-step/snapshot'
local CONFIG = dfhack.getDFPath()..'/dfhack-config/dwarf-step.json'

if runtime and runtime.version ~= VERSION then
    if shutdown then pcall(shutdown) end
    runtime = nil
end
runtime = runtime or {version=VERSION, active=false, units={}, generation=0,
    changes=0, snapshot_units=0, polls=0, max_poll_ms=0, total_poll_ms=0}

local function finite(value)
    return type(value) == 'number' and value == value and value ~= math.huge and value ~= -math.huge
end

local function load_preferences()
    local defaults = {schema=1, enabled=true, angle=10, duration=200, facing=true, creatures=true, lower=true}
    local source = CONFIG
    if not dfhack.filesystem.exists(source) then
        -- A process interruption between the two renames must not reset an
        -- explicitly disabled preference on the next launch.
        source = CONFIG..'.previous'
        if not dfhack.filesystem.exists(source) then return defaults end
    end
    local ok, data = pcall(json.decode_file, source)
    if not ok or type(data) ~= 'table' or data.schema ~= 1 or type(data.enabled) ~= 'boolean'
        or (data.facing ~= nil and type(data.facing) ~= 'boolean')
        or (data.lower ~= nil and type(data.lower) ~= 'boolean')
        or not finite(data.angle) or data.angle < 0 or data.angle > 14
        or (data.duration ~= nil and (not finite(data.duration) or data.duration%1 ~= 0
            or data.duration < 100 or data.duration > 300)) then
        runtime.config_error = 'Settings could not be read; auto-start is disabled. Use dwarf-walking on/off to save new settings.'
        defaults.enabled=false
        return defaults
    end
    return {schema=1, enabled=data.enabled, angle=data.angle, duration=data.duration or 200,
        facing=data.facing ~= false, creatures=data.creatures ~= false, lower=data.lower ~= false}
end
preferences = preferences or load_preferences()
if preferences.facing==nil then preferences.facing=true end
if preferences.creatures==nil then preferences.creatures=true end
if preferences.lower==nil then preferences.lower=true end

local function persist(next_preferences)
    local temporary = CONFIG..'.tmp'
    local backup = CONFIG..'.previous'
    local ok, err = pcall(function()
        json.encode_file(next_preferences, temporary)
        if dfhack.filesystem.exists(CONFIG) then
            -- Windows rename does not replace an existing file. Keep the old
            -- complete settings until the new file is ready to take its place.
            os.remove(backup)
            local moved, why = os.rename(CONFIG, backup)
            if not moved then error('Cannot preserve settings: '..tostring(why)) end
        end
        local moved, why = os.rename(temporary, CONFIG)
        if not moved then
            if dfhack.filesystem.exists(backup) then os.rename(backup, CONFIG) end
            error('Cannot replace settings: '..tostring(why))
        end
        os.remove(backup)
    end)
    if not ok then os.remove(temporary); return false, tostring(err) end
    preferences = next_preferences
    runtime.config_error = nil
    return true
end

local function save_preferences(changes)
    if runtime.cooperation and dfhack.dwarf_actions_owns_walking then
        return false, 'Actions controls movement. Use dwarf-actions walk to change the active gait.'
    end
    local next_preferences = {}
    for k, v in pairs(preferences) do next_preferences[k] = v end
    for k, v in pairs(changes) do next_preferences[k] = v end
    return persist(next_preferences)
end

local function platform()
    local os_type = tostring(dfhack.getOSType()):lower()
    if os_type ~= 'windows' and os_type ~= 'win32' and os_type ~= 'win64' then
        return false, 'Dwarf Walking currently supports Windows x64 only.'
    end
    local version = dfhack.getDFVersion()
    if version ~= 'v0.53.17 win64 STEAM' and version ~= '53.17' then
        return false, 'Dwarf Walking requires DF 53.17; detected '..tostring(version)..'.'
    end
    return true
end

-- The native renderer also verifies the loaded plugin before installing.
-- Do not infer support from AW's command profile or a numeric range.
local function aw_path()
    if host or not reqscript then return end
    local ok,file=pcall(function()
        return reqscript('internal/dwarf-step/animation-events').renderer_path('walking')
    end)
    if ok then return file end
end

local function bundled(release)
    return release=='53.17-r1' or release=='53.17-r2'
end

local function native_release(release)
    if bundled(release) then return true end
    if host then return host.renderer.supported() end
    return aw_path()~=nil
end

local function compatible()
    local ok,why=platform()
    if not ok then return false,why end
    local hack=dfhack.getDFHackVersion()
    if native_release(hack) or (not host and runtime.basic and hack==runtime.basic_release) then return true end
    return false,'Dwarf Walking native gait requires DFHack 53.17-r1 or 53.17-r2. Basic movement requires a supported AnvilWeave host profile. Detected '..tostring(hack)..'.'
end

local function ready()
    return dfhack.isMapLoaded() and dfhack.world.isFortressMode()
end

local function command(...)
    local text, code = dfhack.run_command_silent(...)
    return code == 0, text
end

local function read_base()
    if runtime.cooperation and runtime.cooperation.readMovement then
        return assert(runtime.cooperation.readMovement())
    end
    local ok, text = command('smooth-movement')
    if not ok then error('smooth-movement is unavailable: '..tostring(text)) end
    return {enabled=text:find('smooth-movement: enabled', 1, true) ~= nil,
        flip=text:find('sprite flipping: on', 1, true) ~= nil,
        zlevel=text:find('lower z-level animation: on', 1, true) ~= nil}
end

local function must_command(...)
    local ok, text = command(...)
    if not ok then error(tostring(text)) end
end

local function native_module()
    if not platform() or not native_release(dfhack.getDFHackVersion()) then
        error('The native gait renderer requires Windows DF 53.17 with DFHack 53.17-r1 or 53.17-r2.')
    end
    if host and not runtime.native then
        runtime.native=host.renderer.native()
        runtime.native_path=host.renderer.path and host.renderer.path() or host.path
    end
    if not runtime.native then
        local script = dfhack.findScript('dwarf-walking')
        if type(script) ~= 'string' then error('Cannot locate the installed Dwarf Walking script.') end
        local directory = script:gsub('\\', '/'):match('^(.*)/[^/]+$')
        if not directory then error('Cannot locate the Dwarf Walking mod directory.') end
        local path = aw_path()
        if not path then
            assert(bundled(dfhack.getDFHackVersion()),'AW renderer is unavailable')
            path=directory..'/internal/dwarf-step/dwarf-step-native.dll'
        end
        local loader, err = package.loadlib(path, 'luaopen_dwarf_step_native')
        if not loader then error('Cannot load the native mod. Restart after installing the complete Windows package: '..tostring(err)) end
        runtime.native = loader()
        runtime.native_path = path
    end
    if type(runtime.native) ~= 'table' or runtime.native.status().version ~= VERSION
        or not runtime.native.status().viewport_guard or not runtime.native.status().animation_timing
        or not runtime.native.status().viewport_live_binding or not runtime.native.status().viewport_continuity
        or not runtime.native.status().empty_frame_guard or not runtime.native.status().late_empty_frame_guard or not runtime.native.status().complete_frame_reuse or not runtime.native.status().terrain_pan_sync
        or not runtime.native.status().stationary_frame_history or not runtime.native.status().expanded_redraw_guard then
        error('Dwarf Walking native version differs from its script. Fully restart after updating the mod.')
    end
    return runtime.native
end

local function restore_base(respect_external_disable)
    local prior = runtime.prior
    if not prior then return true end
    local ok, err = pcall(function()
        local current = read_base()
        if respect_external_disable and not current.enabled then return end
        -- Enable first: upstream resets its two options when enabled.
        if prior.enabled then
            if not current.enabled then must_command('enable', 'smooth-movement') end
            must_command('smooth-movement', 'flip', prior.flip and 'on' or 'off')
            must_command('smooth-movement', 'zlevel', prior.zlevel and 'on' or 'off')
        else
            if current.enabled then must_command('disable', 'smooth-movement') end
            must_command('smooth-movement', 'flip', prior.flip and 'on' or 'off')
            must_command('smooth-movement', 'zlevel', prior.zlevel and 'on' or 'off')
        end
    end)
    if ok then runtime.prior = nil; runtime.restore_error = nil; return true end
    runtime.restore_error = tostring(err)
    -- Retain the original snapshot so another off/unload can retry.
    return false, runtime.restore_error
end

local function stop_renderer(respect_external_disable)
    repeat_util.cancel(KEY)
    local release_needed = runtime.active or runtime.prior or runtime.release_pending
    runtime.active = false
    runtime.generation = runtime.generation+1
    runtime.units = {}
    runtime.sampling_cache = nil
    runtime.snapshot_units = 0
    runtime.snapshot_extra_creatures = 0
    runtime.last_poll_started_ms = nil
    if runtime.native and release_needed then
        local release = runtime.native.release_hooks or function() return runtime.native.set_enabled(false) end
        local ok, err = release()
        runtime.release_pending = not ok
        runtime.native.clear()
        if not ok then
            runtime.error = tostring(err)
            restore_base(respect_external_disable)
            return false, runtime.error
        end
    end
    return restore_base(respect_external_disable)
end

function shutdown(respect_external_disable)
    local ok, err = stop_renderer(respect_external_disable)
    if ok and runtime.cooperation then
        runtime.cooperation.stop(dfhack.dwarf_actions_owns_walking and preferences.enabled and ready())
    end
    return ok, err
end

-- A lower-level step has a world-space origin even during a camera pan.
-- Only its viewport position changes between snapshots of the same event.
local function new_step_event(now,dx,dy,stair)
    runtime.floor_step_serial=(runtime.floor_step_serial or 0)%2147483647+1
    return {dx=dx,dy=dy,stair=stair,serial=runtime.floor_step_serial,start=now}
end

local function update_event_row(event,id,rx,ry,side,retarget,gait,scale)
    if event.rx~=rx or event.ry~=ry or event.gait~=gait or event.scale~=scale then
        event.rx,event.ry,event.gait,event.scale=rx,ry,gait,scale
        local row=('%d %d %d %d %d %d %d %d %d %d'):format(
            id,rx,ry,side,retarget,gait,scale,event.dx,event.dy,event.serial)
        event.row=row..(event.stair and (' %d\n'):format(event.stair) or '\n')
    end
end

function update_snapshot()
    local epoch=runtime.generation
    local cache=runtime.sampling_cache
    if not cache or cache.epoch~=epoch then
        cache={epoch=epoch,actors={},lines={},actor_lines={},species={},humanoid_castes={},smooth={}}
        runtime.sampling_cache=cache
    end
    local lines,actors=cache.lines,cache.actor_lines
    local old_lines,old_actors=#lines,#actors
    local count,actor_count,changes=0,0,0
    local generation=(runtime.scan_generation or 0)+1
    runtime.scan_generation=generation
    local wx,wy,wz=df.global.window_x,df.global.window_y,df.global.window_z
    local same_floor=wz==cache.wz
    cache.wz=wz
    local now
    local viewport=df.global.gps.main_viewport
    local width,height=viewport and viewport.dim_x,viewport and viewport.dim_y
    local bounded=type(width)=='number' and type(height)=='number' and width>0 and height>0
    local x0,y0=wx-4,wy-4
    local x1,y1=wx+(width or 0)+4,wy+(height or 0)+4
    local occupancy=runtime.native.occupancy_snapshot
    local lower={}
    local depth_limit=1
    if preferences.lower and runtime.native.lower_steps and bounded then
        for slot=0,7 do
            local below=df.global.gps.lower_viewport[slot]
            if below and below.flag.active and below.dim_x==width and below.dim_y==height then
                lower[slot+1]={tiles={},moving={}}
                depth_limit=slot+1
            end
        end
    end
    local raws=df.global.world.raws.creatures.all
    local races,castes=cache.species,cache.humanoid_castes
    local expand_creatures=preferences.creatures
    if expand_creatures and not cache.dwarf_length then cache.dwarf_length=dwarf_reference_length(raws) end
    local extra_count,visible_floor_steps=0,0
    local units,smooth=runtime.units,cache.smooth
    local feed=runtime.motion and runtime.motion.read()
    local isActive,isCitizen,isResident=dfhack.units.isActive,dfhack.units.isCitizen,dfhack.units.isResident
    -- Ask DFHack to filter before crossing into Lua. Keep an extra tile and
    -- both adjacent floors for the previous position of a ramp/stair arrival.
    local candidates=df.global.world.units.active
    if host and bounded then
        candidates=dfhack.units.getUnitsInBox(x0-1,y0-1,wz-depth_limit,x1,y1,wz+1)
    end
    for _,unit in ipairs(candidates)do
        if isActive(unit)then
            local pos=unit.pos
            local x,y,z=pos.x,pos.y,pos.z
            local visible=z==wz and x>=0 and y>=0 and
                (not bounded or (x>=x0 and y>=y0 and x<x1 and y<y1))
            local id=unit.id
            local rx,ry=x-wx,y-wy
            local in_view=not bounded or (rx>=0 and ry>=0 and rx<width and ry<height)
            local below=lower[wz-z]
            local depth=in_view and below
            local tile_index
            if depth then
                tile_index=rx*height+ry
                depth.tiles[tile_index]=depth.tiles[tile_index]==nil and id or false
            end
            if occupancy and visible then
                local a=cache.actors[id]
                if not a then a={};cache.actors[id]=a end
                if a.x~=rx or a.y~=ry then
                    a.x=rx;a.y=ry;a.row=('%d %d %d 1\n'):format(id,rx,ry)
                end
                a.seen=generation;actor_count=actor_count+1;actors[actor_count]=a.row
            end
            local race=unit.race
            local species=races[race]
            if species==nil then
                local raw=raws[race]
                species=raw and raw.creature_id or false
                races[race]=species
            end
            local flags=unit.flags1
            local dwarf=species=='DWARF' and x>=0 and y>=0 and z>=0 and (isCitizen(unit) or isResident(unit))
            -- Ordinary animals already use the actor table on the main floor.
            -- Retain their positions only below the view or near a possible
            -- arrival, never across the whole active population.
            local near_arrival=not dwarf and bounded and (below or z==wz-1 or z==wz+1)
                and x>=x0-1 and y>=y0-1 and x<=x1 and y<=y1
            local tracked=dwarf or (x>=0 and y>=0 and z>=0 and
                (near_arrival or (visible and (expand_creatures or smooth[id]))))
            local walking=tracked and not (flags.on_ground or flags.caged or flags.projectile
                or flags.rider or flags.ridden or (unit.flags2 and unit.flags2.swimming))
            local gait=dwarf and 0 or nil
            if not dwarf and walking and expand_creatures then
                if species=='CAT' or species=='DOG' then
                    gait=2
                elseif species=='DWARF' then
                    gait=1
                elseif species then
                    local race_castes=castes[race]
                    if not race_castes then race_castes={};castes[race]=race_castes end
                    local caste=unit.caste
                    if race_castes[caste]==nil then race_castes[caste]=humanoid_body(unit) end
                    if race_castes[caste] then gait=1 end
                end
            end
            if not gait and walking and (near_arrival or smooth[id]) then gait=SMOOTH_GAIT end
            if gait~=nil then
                local records=gait==SMOOTH_GAIT and smooth or units
                local data=records[id]
                -- A shared step can arrive before or after this frame. Only
                -- accept a step that joins the last and current native tiles.
                local move=gait~=SMOOTH_GAIT and feed and feed.moves[id]
                if move and (move.x~=x or move.y~=y or move.z~=z) then move.phase=nil;move=nil end
                local step=data and data.step or 0
                if move and not data and move.phase then
                    step=move.phase
                    feed.resumed=feed.resumed+1
                end
                local floor_step=data and data.floor_step
                local lower_step=depth and same_floor and walking and data and data.lower_step
                if floor_step or lower_step then
                    now=now or dfhack.getTickCount()
                    if floor_step and (not walking or not same_floor or not visible or not in_view or
                        now<floor_step.start or now-floor_step.start>=FLOOR_STEP_SNAPSHOT_MS) then floor_step=nil end
                    if lower_step and (lower_step.blocked or now<lower_step.start or
                        now-lower_step.start>=FLOOR_STEP_SNAPSHOT_MS) then lower_step=nil end
                end
                if data and (data.x~=x or data.y~=y or data.z~=z)then
                    local dx,dy,dz=data.x-x,data.y-y,z-data.z
                    local adjacent=math.abs(dx)<=1 and math.abs(dy)<=1
                    floor_step=nil
                    lower_step=nil
                    if dz==0 and adjacent then
                        step=step+1;changes=changes+1
                        if depth and same_floor and walking and data.walking and
                            (dwarf or (tile_shape(x,y,z)~=df.tiletype_shape.EMPTY and
                                tile_shape(data.x,data.y,z)~=df.tiletype_shape.EMPTY)) then
                            now=now or dfhack.getTickCount()
                            lower_step=new_step_event(now,dx,dy)
                        end
                    elseif walking and data.walking and adjacent and math.abs(dz)==1 and (visible or data.z==wz) then
                        local vertical=dx==0 and dy==0
                        local valid=vertical and is_stair_step(x,y,math.min(z,data.z)) or
                            (not vertical and is_ramp_step(data,x,y,z))
                        if valid then
                            step=step+1;changes=changes+1
                            -- Camera XY changes reproject the same event. A
                            -- floor switch must never replay an old arrival.
                            if visible and in_view and same_floor then
                                now=now or dfhack.getTickCount()
                                -- Enter a lower ramp from its edge, since the
                                -- upper position may project onto a wall.
                                local span=dz>0 and 2 or 1
                                floor_step=new_step_event(now,dx*span,dy*span,vertical and dz or nil)
                            end
                        else
                            step=0
                        end
                    else step=0 end
                    if gait~=SMOOTH_GAIT and feed and step>0 then
                        data.from_x,data.from_y,data.from_z=data.x,data.y,data.z
                        data.changed=feed.checked
                    else data.changed=nil end
                end
                if not data then data={};records[id]=data end
                data.x=x;data.y=y;data.z=z;data.step=step;data.seen=generation
                data.walking=walking;data.floor_step=floor_step;data.lower_step=lower_step
                if gait~=SMOOTH_GAIT and (runtime.cooperation or host) then
                    data.visible_gait=visible and walking and gait or nil
                    data.moving,data.direction=move and move.moving,move and move.direction
                    data.move_tick,data.turn_tick=move and move.tick,move and move.turn
                    if move then
                        move.phase=step
                        -- A three-tick observation can confirm a stride
                        -- already rendered. Never play that stride again.
                        if data.changed and move.tick>=data.changed and move.tick-data.changed<=3
                            and move.fx==data.from_x and move.fy==data.from_y and move.fz==data.from_z then
                            feed.steps=feed.steps+1
                            data.changed=nil
                        end
                    end
                end
                if lower_step or (visible and walking and (gait~=SMOOTH_GAIT or floor_step)) then
                    local side=step%2==1 and -1 or 1
                    local retarget=step>=2 and 1 or 0
                    local scale=gait==1 and species~='DWARF' and humanoid_lean_percent(unit,cache.dwarf_length) or 100
                    local event=lower_step or floor_step
                    if event then
                        update_event_row(event,id,rx,ry,side,retarget,gait,scale)
                    elseif data.row_x~=rx or data.row_y~=ry or data.row_side~=side or data.row_retarget~=retarget
                        or data.row_gait~=gait or data.row_scale~=scale then
                        data.row_x=rx;data.row_y=ry;data.row_side=side;data.row_retarget=retarget
                        data.row_gait=gait;data.row_scale=scale
                        data.row=scale<100 and ('%d %d %d %d %d %d %d\n'):format(id,rx,ry,side,retarget,gait,scale)
                            or gait>0 and ('%d %d %d %d %d %d\n'):format(id,rx,ry,side,retarget,gait)
                            or ('%d %d %d %d %d\n'):format(id,rx,ry,side,retarget)
                    end
                    if lower_step then
                        lower_step.id,lower_step.index=id,tile_index
                        depth.moving[#depth.moving+1]=lower_step
                    else
                        count=count+1
                        lines[count]=floor_step and floor_step.row or data.row
                        if floor_step then visible_floor_steps=visible_floor_steps+1 end
                        if gait>0 and gait~=SMOOTH_GAIT then extra_count=extra_count+1 end
                    end
                end
                if gait==SMOOTH_GAIT and visible and not floor_step then smooth[id]=nil end
            end
        end
    end
    for id,data in pairs(units)do if data.seen~=generation then units[id]=nil end end
    for id,data in pairs(smooth)do if data.seen~=generation then smooth[id]=nil end end
    for id,data in pairs(cache.actors)do if data.seen~=generation then cache.actors[id]=nil end end
    for i=count+1,old_lines do lines[i]=nil end
    for i=actor_count+1,old_actors do actors[i]=nil end
    local _,viewport_address=df.sizeof(viewport)
    local _,viewport_slot=df.sizeof(df.global.gps:_field('main_viewport'))
    local lower_wires,deepest,lower_count={},0,0
    for i,depth in pairs(lower) do
        local rows={}
        for _,unit in ipairs(depth.moving) do
            if depth.tiles[unit.index]==unit.id then
                rows[#rows+1]=unit.row
            else
                -- Separating later must not replay a hidden step.
                unit.blocked=true
            end
        end
        if #rows>0 then lower_wires[i]=table.concat(rows);deepest=math.max(deepest,i);lower_count=lower_count+#rows end
    end
    for i=1,deepest do lower_wires[i]=lower_wires[i] or '' end
    local ok,err
    if deepest>0 and occupancy then
        ok,err=runtime.native.snapshot(table.concat(lines),viewport_address,viewport_slot,table.concat(actors),wx,wy,wz,
            table.unpack(lower_wires,1,deepest))
    elseif occupancy and (visible_floor_steps>0 or runtime.native.work_snapshot_version==1) then
        ok,err=runtime.native.snapshot(table.concat(lines),viewport_address,viewport_slot,table.concat(actors),wx,wy,wz)
    elseif occupancy then ok,err=runtime.native.snapshot(table.concat(lines),viewport_address,viewport_slot,table.concat(actors))
    else ok,err=runtime.native.snapshot(table.concat(lines),viewport_address,viewport_slot)end
    if not ok then error('Snapshot rejected: '..tostring(err))end
    runtime.snapshot_units=count;runtime.snapshot_extra_creatures=extra_count;runtime.snapshot_lower_units=lower_count
    runtime.changes=runtime.changes+changes
end

function poll()
    if not runtime.active then return end
    if not ready() then shutdown(); return end
    local started = dfhack.getTickCount()
    if runtime.last_poll_started_ms and started >= runtime.last_poll_started_ms then
        runtime.poll_gap_ms = started-runtime.last_poll_started_ms
        runtime.max_poll_gap_ms = math.max(runtime.max_poll_gap_ms or 0,runtime.poll_gap_ms)
    end
    runtime.last_poll_started_ms = started
    local ok, err = pcall(function()
        if not runtime.last_health_ms or started-runtime.last_health_ms >= 250 then
            runtime.last_health_ms = started
            local health = not runtime.basic and runtime.native.status()
            if health and (health.restart_required or health.healthy == false) then error(health.error or 'Native dependency changed; restart DF.') end
            local base = read_base()
            if not base.enabled then
                shutdown(true)
                runtime.error = 'smooth-movement was disabled externally. Run dwarf-walking on to resume.'
                return
            end
            local lower=runtime.basic==true and preferences.lower
            if base.flip ~= preferences.facing or base.zlevel~=lower then
                error('smooth-movement flip/zlevel changed externally. Dwarf Walking stopped; run dwarf-walking on to resume.')
            end
            if health and not health.active then
                local rebound, why = runtime.native.set_enabled(true)
                if not rebound then error(why) end
            end
        end
        if runtime.active and not runtime.basic then update_snapshot() end
    end)
    local duration = math.max(0, dfhack.getTickCount()-started)
    runtime.polls = runtime.polls+1
    runtime.total_poll_ms = runtime.total_poll_ms+duration
    runtime.max_poll_ms = math.max(runtime.max_poll_ms, duration)
    if not ok then
        runtime.error = tostring(err)
        shutdown()
        dfhack.printerr('Dwarf Walking stopped: '..runtime.error)
    end
end

local function start_renderer(managed)
    if not host and dfhack.dwarf_actions_owns_walking then
        return false, 'Use the Dwarf Actions walking button to switch renderers.'
    end
    if runtime.active then return true end
    local supported, why = compatible()
    if not supported then return false, why end
    if not ready() then return false, 'Load a fortress map before starting Dwarf Walking.' end
    local renderer = df.global.enabler and df.global.enabler.renderer
    if not renderer or not tostring(renderer._type):find('renderer_2d', 1, true) then
        return false, 'Dwarf Walking requires the SDL 2D renderer.'
    end
    if runtime.prior then
        local restored, restore_error = restore_base()
        if not restored then return false, restore_error end
    end
    local ok, err = pcall(function()
        local n
        if runtime.basic then
            assert(managed and not host and runtime.cooperation and runtime.cooperation.basic,
                'Basic movement needs an active AnvilWeave connection.')
        else n=native_module() end
        -- Capture before changing *any* upstream setting. Every failure path
        -- below rolls back this complete snapshot, including failed install.
        runtime.prior = read_base()
        if not runtime.prior.enabled then must_command('enable', 'smooth-movement') end
        must_command('smooth-movement', 'flip', preferences.facing and 'on' or 'off')
        must_command('smooth-movement', 'zlevel', runtime.basic and preferences.lower and 'on' or 'off')
        if runtime.basic then
            runtime.active,runtime.error,runtime.last_health_ms=true,nil,nil
            runtime.generation=runtime.generation+1
            return
        end
        local installed, install_error = n.install()
        if not installed then error(install_error) end
        local configured, configure_error = n.set_angle(preferences.angle)
        if not configured then error(configure_error) end
        local timed, timing_error = n.set_duration(preferences.duration)
        if not timed then error(timing_error) end
        local function configure_status_tiles(setter, first, last)
            if not setter then return end
            local tiles, seen = {}, {}
            local find = dfhack.screen and dfhack.screen.findGraphicsTile
            if find then
                for row=first,last do
                    local found, color, gray = pcall(find, 'UNIT_STATUS', 0, row)
                    if found then
                        for _,tile in pairs{color,gray} do
                            if type(tile)=='number' and tile>0 and tile%1==0 and not seen[tile] then
                                tiles[#tiles+1]=tile;seen[tile]=true
                            end
                        end
                    end
                end
            end
            local configured_tiles, tile_error = setter(table.unpack(tiles))
            if not configured_tiles then error(tile_error) end
        end
        configure_status_tiles(n.set_foot_status_tiles,37,40)
        configure_status_tiles(n.set_head_status_tiles,0,36)
        runtime.units = {}; runtime.changes = 0; runtime.snapshot_units = 0
        update_snapshot()
        local activated, activate_error = n.set_enabled(true)
        if not activated then error(activate_error) end
        runtime.active = true
        runtime.error = nil
        runtime.last_health_ms = nil
        runtime.last_poll_started_ms = nil
        runtime.generation = runtime.generation+1
        if not managed then repeat_util.scheduleEvery(KEY, 1, 'frames', function() poll() end) end
    end)
    if not ok then
        runtime.error = tostring(err)
        stop_renderer()
        return false, runtime.error
    end
    return runtime.active, runtime.error
end

function enable_step(managed)
    if runtime.cooperation then return runtime.cooperation.start() end
    if runtime.aw_state and runtime.aw_state.state=='blocked' then
        return false, 'AnvilWeave blocked Walking. Check anvilweave doctor and reconnect.'
    end
    return start_renderer(host and managed==true)
end

function set_preference(value)
    if type(value) ~= 'boolean' then return false, 'Enabled preference must be boolean.' end
    local saved, err = save_preferences({enabled=value})
    if not saved then return false, err end
    if not value then return shutdown() end
    if not ready() then return true end
    return enable_step()
end

function set_angle(value)
    if runtime.basic then return false,'Angle requires the native gait renderer.' end
    if not finite(value) or value < 0 or value > 14 then return false, 'Angle must be between 0 and 14 degrees.' end
    local old_angle = preferences.angle
    if runtime.active then
        local ok, err = runtime.native.set_angle(value)
        if not ok then return false, err end
    end
    local ok, err = save_preferences({angle=value})
    if not ok and runtime.active then runtime.native.set_angle(old_angle) end
    return ok, err
end

function set_duration(value)
    if runtime.basic then return false,'Duration requires the native gait renderer.' end
    if not finite(value) or value%1 ~= 0 or value < 100 or value > 300 then
        return false, 'Duration must be a whole number between 100 and 300 milliseconds.'
    end
    local old_duration = preferences.duration
    if runtime.active then
        local ok, err = runtime.native.set_duration(value)
        if not ok then return false, err end
    end
    local ok, err = save_preferences({duration=value})
    if not ok and runtime.active then runtime.native.set_duration(old_duration) end
    return ok, err
end

local function set_base_option(key,option,value)
    local old=preferences[key]
    local function apply(v) must_command('smooth-movement',option,v and 'on' or 'off') end
    if runtime.active then
        local changed,why=pcall(apply,value)
        if not changed then return false,tostring(why) end
    end
    local saved,why=save_preferences({[key]=value})
    if not saved and runtime.active then
        local restored,restore_error=pcall(apply,old)
        if not restored then
            runtime.error=key..' setting rollback failed: '..tostring(restore_error)
            shutdown()
        end
    end
    return saved,why
end

function set_facing(value)
    if type(value)~='boolean' then return false,'Facing preference must be boolean.' end
    return set_base_option('facing','flip',value)
end

function set_creatures(value)
    if runtime.basic then return false,'Creature stepping requires the native gait renderer.' end
    if type(value)~='boolean' then return false,'Creatures preference must be boolean.' end
    return save_preferences({creatures=value})
end

function set_lower(value)
    if type(value)~='boolean' then return false,'Lower-level preference must be boolean.' end
    if runtime.basic then return set_base_option('lower','zlevel',value) end
    return save_preferences({lower=value})
end

function isEnabled() return runtime.active end

function get_status()
    local supported, reason = compatible()
    return {version=VERSION, enabled=runtime.active, preferred_enabled=preferences.enabled,
        renderer_mode=supported and (runtime.basic and 'smooth_movement' or 'native_gait') or 'unsupported',
        angle=preferences.angle, duration_ms=preferences.duration, directional_facing=preferences.facing,
        creatures=preferences.creatures, snapshot_extra_creatures=runtime.snapshot_extra_creatures or 0,
        lower=preferences.lower, snapshot_lower_units=runtime.active and runtime.snapshot_lower_units or 0,
        supported=supported, compatibility_error=not supported and reason or nil,
        error=runtime.error, restore_error=runtime.restore_error, config_error=runtime.config_error,
        config_path=CONFIG, native_path=runtime.native_path, base_prior=runtime.prior,
        anvilweave=runtime.cooperation and runtime.cooperation.report() or runtime.aw_state,
        snapshot_units=runtime.snapshot_units, movement_changes=runtime.changes,
        generation=runtime.generation, polls=runtime.polls, max_poll_ms=runtime.max_poll_ms,
        mean_poll_ms=runtime.polls > 0 and runtime.total_poll_ms/runtime.polls or 0,
        last_poll_started_ms=runtime.last_poll_started_ms,
        poll_gap_ms=runtime.poll_gap_ms or 0,max_poll_gap_ms=runtime.max_poll_gap_ms or 0,
        native=runtime.native and runtime.native.status() or nil,
        df=dfhack.getDFVersion(), dfhack=dfhack.getDFHackVersion()}
end

if host then
    function reload_preferences()
        preferences = load_preferences()
    end
    return
end

-- Only the standalone package uses AnvilWeave. Actions owns its private gait.
local function connect()
    runtime.motion=nil
    runtime.cooperation = nil
    runtime.basic=false
    runtime.basic_release=nil
    local loaded, module = pcall(reqscript, 'internal/dwarf-step/anvilweave')
    if not loaded or type(module)~='table' or type(module.connect)~='function' then
        runtime.aw_state = {connected=false, state='unavailable'}
        return
    end
    local ok, bridge, reason, basic = pcall(module.connect, _ENV, VERSION, ready(),
        start_renderer, stop_renderer, load_preferences,platform(),native_release(dfhack.getDFHackVersion()))
    runtime.cooperation = ok and bridge or nil
    runtime.basic=ok and basic==true
    if runtime.basic then runtime.basic_release=dfhack.getDFHackVersion() end
    runtime.aw_state = {connected=false, state=ok and reason or 'unavailable'}
end

local function auto_start()
    connect()
    if not compatible() then return end
    if preferences.enabled and ready() and not runtime.active and
            (runtime.cooperation or not dfhack.dwarf_actions_owns_walking) then
        local ok, err = enable_step()
        if not ok then dfhack.printerr('Dwarf Walking not started: '..tostring(err)) end
    end
end

dfhack.onStateChange.dwarf_step = function(code)
    if code == SC_MAP_UNLOADED or code == SC_WORLD_UNLOADED then
        runtime.cooperation = nil
        runtime.aw_state = {connected=false, state='waiting_for_fortress'}
        local ok, err = shutdown()
        if not ok then dfhack.printerr('Dwarf Walking settings restoration failed: '..tostring(err)) end
    elseif code == SC_MAP_LOADED then auto_start() end
end
if not runtime.initialized then
    runtime.initialized = true
    auto_start()
end
if dfhack_flags.module then return end

local args = {...}
local action = args[1] or 'status'
if dfhack_flags.enable then action = dfhack_flags.enable_state and 'on' or 'off' end
if action == 'anvilweave' then
    local status=runtime.cooperation and runtime.cooperation.report()
    if not status or not status.connected then
        if runtime.active and dfhack.findScript('anvilweave') then
            local ok, why=shutdown()
            if not ok then qerror(tostring(why)) end
        end
        auto_start()
    elseif status.behavior=='unavailable' then
        runtime.cooperation.retry()
    end
    print(json.encode(get_status().anvilweave))
elseif action == 'on' or action == 'off' then
    local ok, err = set_preference(action == 'on')
    if not ok then qerror('Dwarf Walking: '..tostring(err)) end
    print('Dwarf Walking '..(action == 'off' and 'disabled; preference saved.' or
        (runtime.active and 'enabled; preference saved.' or
        (ready() and 'waiting for rendering control.' or 'will start when a fortress is loaded.'))))
elseif action == 'angle' then
    local ok, err = set_angle(tonumber(args[2]))
    if not ok then qerror(tostring(err)) end
    print(('Dwarf Walking angle saved: %.1f degrees.'):format(preferences.angle))
elseif action == 'duration' then
    local ok, err = set_duration(tonumber(args[2]))
    if not ok then qerror(tostring(err)) end
    print(('Dwarf Walking duration saved: %d milliseconds.'):format(preferences.duration))
elseif action == 'facing' then
    if args[2] then
        if args[2]~='on' and args[2]~='off' then qerror('Usage: dwarf-walking facing on|off') end
        local ok,err=set_facing(args[2]=='on');if not ok then qerror(tostring(err))end
    end
    print('Dwarf Walking directional facing: '..(preferences.facing and 'on' or 'off')..'.')
elseif action == 'creatures' then
    if args[2] then
        if (args[2]~='on' and args[2]~='off') or args[3] then qerror('Usage: dwarf-walking creatures on|off') end
        local ok,err=set_creatures(args[2]=='on');if not ok then qerror(tostring(err))end
    end
    print('Dwarf Walking creature stepping: '..(preferences.creatures and 'on' or 'off')..'.')
elseif action == 'lower' then
    if args[2] then
        if (args[2]~='on' and args[2]~='off') or args[3] then qerror('Usage: dwarf-walking lower on|off') end
        local ok,err=set_lower(args[2]=='on');if not ok then qerror(tostring(err))end
    end
    print('Dwarf Walking lower-level stepping: '..(preferences.lower and 'on' or 'off')..'.')
elseif action == 'status' or action == 'diagnose' then
    local data = get_status()
    if args[2] then json.encode_file(data, args[2]) else print(json.encode(data)) end
elseif action == 'self-test' then
    print(json.encode(native_module().self_test()))
else print(dfhack.script_help()) end
