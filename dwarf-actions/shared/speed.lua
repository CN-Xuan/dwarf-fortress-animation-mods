--@ module = true
local gui = require('gui')
local overlay = require('plugins.overlay')

local presets = {
    {text='0.3x', cap=30, x=0, w=6},
    {text='0.5x', cap=50, x=6, w=6},
    {text='1x', cap=100, x=12, w=4},
    {text='2x', cap=200, x=16, w=4},
}
local walk = {x=21, w=6}
local width, height = walk.x+walk.w, 3
local toolbar_offset, corner_controls = 32, 9
local default_pos = {x=1, y=-1}

-- Track the cap we changed across overlay rescans within the same world.
session = session or {}
local skin = 'gold-toolbar-1'
if session.ui_skin ~= skin then
    session.ui_tiles = {}
    session.ui_skin = skin
end

local function set_cap(cap)
    if cap == 0 then
        -- The game accepts an uncapped setting in init.txt. setfps requires 1 or higher.
        local enabler = df.global.enabler
        enabler.fps = 0
        enabler.fps_per_gfps = 0
        return true
    end
    local output, code = dfhack.run_command_silent('setfps', tostring(cap))
    if code == 0 then return true end
    dfhack.printerr('Dwarf Actions: '..output)
end

local function select_cap(cap)
    local current = df.global.enabler.fps
    if current == cap then return true end
    if set_cap(cap) then
        if current ~= session.applied_cap then session.previous_cap = current end
        session.applied_cap = cap
        return true
    end
    return false,'Unable to change the simulation speed.'
end

local function can_restore()
    return session.applied_cap~=nil and session.applied_cap==df.global.enabler.fps
end

local function restore_cap()
    local ok=not can_restore() or set_cap(session.previous_cap)
    session.previous_cap, session.applied_cap = nil, nil
    if not ok then return false,'Unable to restore the original simulation speed.' end
    return true
end

function set_speed(value)
    if not dfhack.isMapLoaded() or not dfhack.world.isFortressMode() then
        return false,'Load a fortress first.'
    end
    if value=='reset' then return restore_cap() end
    for _,preset in ipairs(presets) do
        if value==preset.text then return select_cap(preset.cap) end
    end
    return false,'Use dwarf-actions speed 0.3x|0.5x|1x|2x|reset'
end

dfhack.onStateChange['dwarf-actions-speed'] = function(code)
    if code == SC_MAP_UNLOADED or code == SC_WORLD_UNLOADED then restore_cap() end
end

Speed = defclass(Speed, overlay.OverlayWidget)
Speed.ATTRS{
    desc='Switch fortress simulation speed and dwarf walking mode.',
    viewscreens='dwarfmode/Default',
    default_enabled=true,
    default_pos=default_pos,
    frame={w=width, h=height},
    visible=dfhack.isMapLoaded,
}

function Speed:computeFrame(parent_rect)
    local frame = self.frame
    -- At its default position, follow the center of the stock toolbar.
    -- Keep DFHack's manually positioned overlays where the player moved them.
    if frame.l ~= 0 or frame.b ~= 0 then
        return Speed.super.computeFrame(self, parent_rect)
    end
    local left = parent_rect.width // 2 + toolbar_offset
    local bottom = 0
    if left + width > parent_rect.width - corner_controls then
        left = parent_rect.width - corner_controls - width
        bottom = 4
    end
    return gui.mkdims_wh(math.max(0, left), parent_rect.height - height - bottom, width, height)
end

local function preset_at(x)
    if not x then return end
    for _, preset in ipairs(presets) do
        if x >= preset.x and x < preset.x+preset.w then
            return preset
        end
    end
end

local styles = {
    normal={text=COLOR_GREY, ink=0xcac7b9, edge=0x363d38, light=0x555c53, face=0x242823},
    hover={text=COLOR_WHITE, ink=0xffecc0, edge=0xa57d22, light=0xe5bc50, face=0x33382b},
    selected={text=COLOR_YELLOW, ink=0xffdf79, edge=0xb88516, light=0xffd85c, face=0x40361d},
    selected_hover={text=COLOR_YELLOW, ink=0xffefb2, edge=0xdba92c, light=0xffed99, face=0x4c4123},
    mode={text=COLOR_LIGHTCYAN, ink=0xb7e1ce, edge=0x61705a, light=0x9aab7c, face=0x21342c},
    mode_hover={text=COLOR_WHITE, ink=0xe6f4d5, edge=0xb29b42, light=0xe3ce77, face=0x304737},
    disabled={text=COLOR_GREY, ink=0x848d82, edge=0x333b34, light=0x4d584c, face=0x222922},
}
local pen_cache = {}
local letter_pen = {fg=COLOR_WHITE, keep_lower=true}
local glyphs = {
    ['0']={14,17,19,21,25,17,14}, ['1']={4,12,4,4,4,4,14},
    ['2']={14,17,1,2,4,8,31}, ['3']={30,1,1,14,1,1,30},
    ['5']={31,16,16,30,1,1,30}, ['.']={0,0,0,0,0,6,6},
    x={0,0,17,10,4,10,17},
    A={14,17,17,31,17,17,17}, D={30,17,17,17,17,17,30}, F={31,16,16,30,16,16,16},
    W={17,17,17,21,21,27,17}, L={16,16,16,16,16,16,31}, K={17,18,20,24,20,18,17},
    R={30,17,17,30,20,18,17}, S={15,16,16,14,1,1,30}, T={31,4,4,4,4,4,4},
}

local function rgba(rgb)
    -- SDL RGBA32 stores red in the first byte.
    return 0xff000000 | ((rgb & 0xff0000) >> 16) | (rgb & 0xff00) | ((rgb & 0xff) << 16)
end

local function panel_color(x,y,left,right)
    if y==0 or y==35 or (left and x==0) or (right and x==23) then return 0x080b08 end
    if y==1 or (left and x==1) then return 0xffdf36 end
    if y==34 or (right and x==22) then return 0xc5980c end
    if y==2 or (left and x==2) then return 0xc9a31b end
    if y==33 or (right and x==21) then return 0x6c5015 end
    if y==3 or y==32 or (left and x==3) or (right and x==20) then return 0x342d15 end
    return 0x171c16
end

local function make_tiles(style,role)
    local pixels = {}
    for y=0,35 do
        for x=0,23 do
            -- Bake the chassis into the same tile: the game has only one
            -- lower UI texture slot, so three stacked layers would overwrite.
            local color=panel_color(x,y,role=='left',role=='right')
            if x>=3 and x<=20 and y>=5 and y<=30 then
                color=style.face
                if x==3 or y==30 then color=0x0c110d
                elseif y==5 or x==19 then color=style.light
                elseif x==4 or x==20 or y==29 then color=style.edge
                elseif y==6 then color=0x151a13 end
            end
            pixels[#pixels+1] = rgba(color)
        end
    end
    return dfhack.textures.createTileset(pixels,24,36,8,12)
end

local function make_panel_tiles()
    local pixels={}
    for y=0,35 do for x=0,23 do
        pixels[#pixels+1]=rgba(panel_color(x,y,true,true))
    end end
    return dfhack.textures.createTileset(pixels,24,36,8,12)
end

local function tile_pens(name, style, role)
    if not dfhack.screen.inGraphicsMode() then return end
    session.ui_tiles = session.ui_tiles or {}
    local tiles = session.ui_tiles[name]
    if not tiles then
        tiles = name=='panel' and make_panel_tiles() or make_tiles(style,role)
        session.ui_tiles[name] = tiles
    end
    if #tiles ~= 9 then return end
    local pens = pen_cache[name] or {}
    pen_cache[name] = pens
    for i, handle in ipairs(tiles) do
        local tile = dfhack.textures.getTexposByHandle(handle)
        if tile <= 0 then return end
        if not pens[i] then pens[i] = {ch=32, fg=COLOR_WHITE, write_to_lower=true} end
        pens[i].tile=tile
    end
    return pens
end

local function draw_panel(dc)
    local pens=tile_pens('panel')
    if not pens then return end
    for y=0,height-1 do
        local i=y*3+1
        dc:fill(0,y,0,y,pens[i])
        dc:fill(1,y,width-2,y,pens[i+1])
        dc:fill(width-1,y,width-1,y,pens[i+2])
    end
    -- The gap between speed and gait stays non-clickable, like before.
    -- A narrow inset rail separates the two groups inside the gold chassis.
    session.ui_divider=session.ui_divider or dfhack.textures.createTile((function()
        local pixels={}
        for y=0,11 do for x=0,7 do
            local color=0x171c16
            if x==3 then color=0x6c5015 elseif x==4 then color=0xb49732 end
            pixels[#pixels+1]=rgba(color)
        end end
        return pixels
    end)(),8,12)
    local tile=dfhack.textures.getTexposByHandle(session.ui_divider)
    if tile>0 then dc:seek(20,1):tile(' ',tile,{fg=COLOR_WHITE,write_to_lower=true}) end
end

local function label_tile(char, ink)
    session.ui_letters = session.ui_letters or {}
    local letters = session.ui_letters[ink] or {}
    session.ui_letters[ink] = letters
    if not letters[char] then
        local pixels, shape = {}, glyphs[char]
        local color = rgba(ink)
        for y=0,11 do
            local row = shape[y-1] or 0
            for x=0,7 do
                pixels[#pixels+1] = x>=1 and x<=5 and (row & (1 << (5-x)))~=0 and color or 0
            end
        end
        letters[char] = dfhack.textures.createTile(pixels,8,12)
    end
    return dfhack.textures.getTexposByHandle(letters[char])
end

local function draw_button(dc, button, label, state)
    local style = styles[state]
    local left, right = button.x, button.x+button.w-1
    local role=button.x==0 and 'left' or button==walk and 'right' or 'middle'
    local pens = tile_pens(role=='middle' and state or state..':'..role,style,role)
    if pens then
        for y=0,height-1 do
            local i = y*3+1
            dc:fill(left,y,left,y,pens[i])
            dc:fill(left+1,y,right-1,y,pens[i+1])
            dc:fill(right,y,right,y,pens[i+2])
        end
    else
        dc:fill(left,0,right,height-1,gui.CLEAR_PEN)
        gui.paint_frame(dc,gui.mkdims_wh(left,0,button.w,height),gui.FRAME_INTERIOR)
    end
    dc:seek(left+(button.w-#label)//2,1)
    if not pens then
        dc:string(label,style.text)
        return
    end
    -- DF gives character drawing its own black background. Composite these
    -- transparent glyph textures over the button face instead.
    for i=1,#label do
        local tile = label_tile(label:sub(i,i),style.ink)
        if tile>0 then dc:tile(' ',tile,letter_pen) else dc:advance(1) end
    end
end

function Speed:onRenderFrame(dc, rect)
    local mouse_x = self:getMousePos()
    if not mouse_x or mouse_x<walk.x then
        self.walk_hover_since=nil
        return
    end
    local now = dfhack.getTickCount()
    self.walk_hover_since = self.walk_hover_since or now
    if now-self.walk_hover_since<400 or rect.y1<3 then return end
    local mode, available = self:walk_mode()
    local text = 'Enable Dwarf Actions to switch'
    if mode=='speed_only' then
        text=can_restore() and 'Restore previous simulation speed' or 'Speed only / dwarf-actions status'
    elseif available then
        text = (mode=='walking' and 'Switch to DF' or 'Switch to WALK')..' / Right-click: animations'
    end
    local w = #text+4
    local x = math.max(0,math.min(rect.x2-w+1,dc.width-w))
    local y = rect.y1-3
    dc:fill(x,y,x+w-1,y+2,gui.CLEAR_PEN)
    gui.paint_frame(dc,gui.mkdims_wh(x,y,w,3),gui.FRAME_INTERIOR)
    dc:seek(x+2,y+1):string(text,COLOR_WHITE)
end

function Speed:onRenderBody(dc)
    draw_panel(dc)
    local current = df.global.enabler.fps
    local mouse_x = self:getMousePos()
    local hover = preset_at(mouse_x)
    for _, preset in ipairs(presets) do
        local active = preset.cap == current
        local state = preset==hover and (active and 'selected_hover' or 'hover') or (active and 'selected' or 'normal')
        draw_button(dc,preset,preset.text,state)
    end
    local mode, available = self:walk_mode()
    local label = mode == 'walking' and 'WALK' or 'DF'
    if mode=='speed_only' then label,available='RST',can_restore() end
    local state = not available and 'disabled' or (mouse_x and mouse_x>=walk.x and 'mode_hover' or 'mode')
    draw_button(dc,walk,label,state)
end

function Speed:onInput(keys)
    if not keys._MOUSE_L and not keys._MOUSE_R then return false end
    local x = self:getMousePos()
    if x and x >= walk.x then
        local mode, available = self:walk_mode()
        if mode=='speed_only' then
            if keys._MOUSE_L and can_restore() then restore_cap() end
        elseif keys._MOUSE_R then
            if available then self:animation_settings() end
        elseif available then self:switch_walk() end
        return true
    end
    if not keys._MOUSE_L then return false end
    local preset = preset_at(x)
    if not preset then return false end
    select_cap(preset.cap)
    return true
end

function Speed.overlay_ondisable()
    restore_cap()
end
