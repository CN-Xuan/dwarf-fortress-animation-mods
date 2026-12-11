--@ module = true
local standalone = reqscript('internal/dwarf-actions/renderer')
local mode, prepared = nil, false
local companion, looked_up

local function walking_module()
    if not looked_up then
        if dfhack.findScript('dwarf-walking') then companion = reqscript('dwarf-walking') end
        looked_up = true
    end
    return companion
end

function current() return mode or 'vanilla' end

function can_switch()
    local walking = walking_module()
    return walking and walking.ACTIONS_HANDOFF == 1
end

local function enable_actions(tick)
    if not prepared then
        dfhack.dwarf_actions_owns_walking = true
        local walking = walking_module()
        if walking and walking.runtime.native then
            if walking.ACTIONS_HANDOFF == 1 then
                local ok, why = walking.shutdown()
                if not ok then return nil, why end
            elseif walking.runtime.native.status().installed then
                return nil, 'Update Dwarf Walking to a version with renderer handoff.'
            end
        end
        prepared = true
    end
    return standalone.start(tick)
end

function acquire(tick)
    if not mode then
        local walking = walking_module()
        mode = 'vanilla'
        if walking and walking.ACTIONS_HANDOFF == 1 and
            (walking.runtime.active or walking.get_status().preferred_enabled and walking.enable_step()) then
            mode = 'walking'
        end
    end
    if mode == 'walking' then
        local walking = walking_module().runtime
        if walking.active then return walking.native, walking.generation end
        -- Respect an explicit `dwarf-walking off` for the rest of this map session.
        mode, prepared = 'vanilla', false
    end
    local instance, why = enable_actions(tick)
    if not instance then return nil, why end
    standalone.update(tick)
    return instance.native
end

function switch(tick)
    if not can_switch() then return false, 'A compatible Dwarf Walking is required.' end
    local walking = walking_module()
    if mode ~= 'walking' then
        standalone.stop()
        dfhack.dwarf_actions_owns_walking = nil
        prepared = false
        local ok, why = walking.enable_step()
        if not ok then
            dfhack.dwarf_actions_owns_walking = true
            return false, why
        end
        mode = 'walking'
    else
        dfhack.dwarf_actions_owns_walking = true
        local ok, why = walking.shutdown()
        if not ok then return false, why end
        prepared = true
        local instance, start_error = enable_actions(tick)
        if not instance then
            prepared = false
            dfhack.dwarf_actions_owns_walking = nil
            local resumed, resume_error = walking.enable_step()
            return false, resumed and start_error or start_error..' / '..tostring(resume_error)
        end
        mode = 'vanilla'
    end
    return true
end

function stop()
    standalone.stop()
    mode, prepared = nil, false
    dfhack.dwarf_actions_owns_walking = nil
    companion, looked_up = nil, nil
end
