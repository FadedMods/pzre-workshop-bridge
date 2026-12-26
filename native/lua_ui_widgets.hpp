#pragma once

namespace pzre {
inline constexpr char stockWidgetElements[] = R"lua(
if not stockWidgets then return end

local rootView = {}
local rootScenes = setmetatable({}, {__mode = "k"})
local showPausedMessage, visibleAllUi = true, true
function rootView:size() return #liveUi end
function rootView:isEmpty() return #liveUi == 0 end
function rootView:get(index) return liveUi[index + 1] end
function rootView:contains(element) return rootScenes[element] == liveUi end
function UIManager.getUI() return rootView end
function UIManager.isShowPausedMessage() return showPausedMessage end
function UIManager.setShowPausedMessage(visible) showPausedMessage = not not visible end
function UIManager.isModalVisible()
  for _, root in ipairs(liveUi) do
    if root:isModalVisible() then return true end
  end
  return false
end

local frameMillis = 0
function UIManager.getMillisSinceLastRender() return frameMillis end
function UIManager.getMillisSinceLastUpdate() return frameMillis end
local performance = {}
function performance:getUIRenderFPS()
  return frameMillis > 0 and 1000 / frameMillis or 60
end
function getPerformance() return performance end
local inventoryViews, inventoryTooltips = {}, {}
function UIManager.setPlayerInventory(player, view, pane)
  inventoryViews[player] = view and { view = view, pane = pane } or nil
end
function UIManager.setPlayerInventoryTooltip(player, view, pane)
  inventoryTooltips[player] = view and { view = view, pane = pane } or nil
end
function UIManager.isMouseOverInventory()
  for _, group in ipairs({inventoryViews, inventoryTooltips}) do
    for _, pair in pairs(group) do
      for _, element in pairs(pair) do
        if type(element) == "table" and type(element.isMouseOver) == "function" and element:isMouseOver() then
          return true
        end
      end
    end
  end
  return false
end

local function remove(list, element)
  for i = #list, 1, -1 do
    if list[i] == element then table.remove(list, i) return true end
  end
  return false
end

local uiScenes = {world = liveUi, pause = {}, ["main-menu"] = {}}
local function removeRoot(element)
  local roots = rootScenes[element]
  if roots then remove(roots, element) end
  rootScenes[element] = nil
end
local function addRoot(roots, element)
  if type(element) ~= "table" or rootScenes[element] == roots then return end
  removeRoot(element)
  roots[#roots + 1] = element
  rootScenes[element] = roots
end
function UIManager.AddUI(element) addRoot(liveUi, element) end
function UIManager.RemoveElement(element) if element then removeRoot(element) end end

local function absolute(element)
  local x, y = element.x, element.y
  while element.parent do
    local parent = element.parent
    x, y = x + parent.x, y + parent.y
    if element.scrollWithParent then x, y = x + parent.scrollX, y + parent.scrollY end
    element = parent
  end
  return x, y
end

local function visibleForPlayer(element)
  return element.visible and (element.renderThisPlayerOnly < 0 or getSpecificPlayer(element.renderThisPlayerOnly) ~= nil)
end

local function shown(element)
  while element do
    if not visibleForPlayer(element) then return false end
    if not element.parent then return rootView:contains(element) end
    element = element.parent
  end
  return false
end

-- shown() and absolute() in one parent walk: paint needs both back-to-back with no
-- callback in between, and the old pair walked (and re-read) the whole chain twice.
local function shownAbsolute(element)
  local x, y = element.x, element.y
  local current = element
  while true do
    if not visibleForPlayer(current) then return false, x, y end
    local parent = current.parent
    if not parent then return rootView:contains(current), x, y end
    x, y = x + parent.x, y + parent.y
    if current.scrollWithParent then x, y = x + parent.scrollX, y + parent.scrollY end
    current = parent
  end
end

local function intersect(a, b)
  if not a then return b end
  if not b then return a end
  local x, y = math.max(a.x, b.x), math.max(a.y, b.y)
  local r, d = math.min(a.x + a.w, b.x + b.w), math.min(a.y + a.h, b.y + b.h)
  return { x = x, y = y, w = math.max(0, r - x), h = math.max(0, d - y) }
end

local function inside(rect, x, y)
  return rect and x >= rect.x and y >= rect.y and x < rect.x + rect.w and y < rect.y + rect.h
end

local createElement = UIElement.new
local pointerX, pointerY, hover
local gameMouseX, gameMouseY = getMouseX, getMouseY
function getMouseX() return pointerX or gameMouseX() end
function getMouseY() return pointerY or gameMouseY() end
local held, rightHeld = nil, nil
local pressedClick, previousClickTarget
local parentClip
local captureElement

function UIElement.new(widget)
  local element = createElement(widget)
  element.children = {}
  element.parent = false
  element.enabled = true
  element.renderThisPlayerOnly = -1
  element.scrollX, element.scrollY, element.scrollHeight = 0, 0, 0
  element.scrollWithParent, element.scrollChildren = true, false
  function element:getAbsoluteX() local x = absolute(self) return x end
  function element:getAbsoluteY() local _, y = absolute(self) return y end
  function element:isReallyVisible() return shown(self) end
  function element:isEnabled() return self.enabled end
  function element:setEnabled(enabled) self.enabled = not not enabled end
  function element:setXScroll(x) self.scrollX = tonumber(x) or 0 end
  function element:setYScroll(y) self.scrollY = tonumber(y) or 0 end
  function element:getXScroll() return self.scrollX end
  function element:getYScroll() return self.scrollY end
  function element:setScrollHeight(h) self.scrollHeight = tonumber(h) or 0 end
  function element:getScrollHeight() return self.scrollHeight end
  function element:getScrollWidth() return self.width end
  function element:getScrollChildren() return self.scrollChildren end
  function element:setScrollChildren(value) self.scrollChildren = not not value end
  function element:getScrollWithParent() return self.scrollWithParent end
  function element:setScrollWithParent(value) self.scrollWithParent = not not value end
  function element:setConsumeMouseEvents(value) self.consumeMouse = not not value end
  function element:isConsumeMouseEvents() return rawget(self, "consumeMouse") ~= false end
  function element:setWantMouseEvents(value) self.consumeMouse = not not value end
  function element:isWantMouseEvents() return rawget(self, "consumeMouse") ~= false end
  function element:setCapture(value)
    if value then captureElement = self elseif captureElement == self then captureElement = nil end
  end
  function element:isCapture() return captureElement == self end
  function element:isModalVisible()
    if not shown(self) then return false end
    if self:isCapture() then return true end
    for _, child in ipairs(self.children) do
      if child:isModalVisible() then return true end
    end
    return false
  end
  function element:setAlwaysOnTop(value) self.alwaysOnTop = not not value end
  function element:setUIName(name) self.name = name end
  function element:getUIName() return rawget(self, "name") or "" end
  function element:setFollowGameWorld(value) self.followGameWorld = not not value end
  function element:isFollowGameWorld() return not not rawget(self, "followGameWorld") end
  function element:setRenderThisPlayerOnly(playerNum)
    self.renderThisPlayerOnly = assert(math.tointeger(playerNum), "Expected a player index")
  end
  function element:getRenderThisPlayerOnly() return self.renderThisPlayerOnly end
  function element:setWidthOnly(value) self:setWidth(value) end
  function element:setHeightOnly(value) self:setHeight(value) end
  function element:isPointOver(x, y)
    local isShown, left, top = shownAbsolute(self)
    return isShown and inside({x = left, y = top, w = self.width, h = self.height}, x, y)
  end
  function element:isMouseOver()
    return pointerX ~= nil and self:isPointOver(pointerX, pointerY)
  end
  function element:AddChild(child)
    if type(child) ~= "table" or type(rawget(child, "children")) ~= "table" then return end
    local parent = self
    while parent do if parent == child then return end parent = parent.parent end
    if child.parent == self then return end
    if child.parent then remove(child.parent.children, child) end
    removeRoot(child)
    child.parent = self
    self.children[#self.children + 1] = child
  end
  function element:RemoveChild(child)
    if remove(self.children, child) then child.parent = false end
  end
  function element:ClearChildren()
    for _, child in ipairs(self.children) do child.parent = false end
    self.children = {}
  end
  function element:bringToTop()
    local list = self.parent and self.parent.children or liveUi
    if remove(list, self) then list[#list + 1] = self end
  end
  function element:backMost()
    local list = self.parent and self.parent.children or liveUi
    if remove(list, self) then table.insert(list, 1, self) end
  end
  function element:setStencilRect(x, y, w, h)
    local left, top = absolute(self)
    pzre.drawClip = intersect(parentClip, {x = left + x, y = top + y, w = w, h = h})
  end
  function element:clampToParentX(x)
    x = tonumber(x) or 0
    if not self.parent then return x end
    local px, _ = absolute(self.parent)
    local pw = tonumber(self.parent.width) or 0
    if x < px then return px end
    if x > px + pw then return px + pw end
    return x
  end
  function element:clampToParentY(y)
    y = tonumber(y) or 0
    if not self.parent then return y end
    local _, py = absolute(self.parent)
    local ph = tonumber(self.parent.height) or 0
    if y < py then return py end
    if y > py + ph then return py + ph end
    return y
  end
  function element:clearStencilRect() pzre.drawClip = parentClip end
  function element:setMaxDrawHeight(height) self.maxDrawHeight = tonumber(height) end
  function element:getMaxDrawHeight() return rawget(self, "maxDrawHeight") or -1 end
  function element:clearMaxDrawHeight() self.maxDrawHeight = nil end
)lua" R"lua(
  local function texBounds(texture)
    if texture.pzreBounds then return texture:pzreBounds() end
    return texture:getWidth(), texture:getHeight(), texture:getOffsetX(), texture:getOffsetY()
  end
  function element:DrawTextureScaledUniform(texture, x, y, scale, r, g, b, a)
    if not texture then return end
    local w, h = texBounds(texture)
    recordDraw("DrawTextureScaledColor", texture, x, y, w * scale, h * scale, r, g, b, a)
  end
  function element:DrawTexture(texture, x, y, a)
    if not texture then return end
    local w, h, ox, oy = texBounds(texture)
    recordDraw("DrawTextureScaled", texture, x + ox, y + oy, w, h, a)
  end
  function element:DrawTextureColor(texture, x, y, r, g, b, a)
    if not texture then return end
    local w, h, ox, oy = texBounds(texture)
    recordDraw("DrawTextureScaledColor", texture, x + ox, y + oy, w, h, r, g, b, a)
  end
  function element:DrawLine(x, y, endX, endY, r, g, b, a)
    recordDraw("DrawLine", x, y, endX, endY, r, g, b, a)
  end
  function element:DrawItemIcon(item, x, y, a, w, h)
    if not item then return end
    local tex = type(item.getTex) == "function" and item:getTex() or nil
    if not tex then return end
    local r = type(item.getR) == "function" and tonumber(item:getR()) or 1
    local g = type(item.getG) == "function" and tonumber(item:getG()) or 1
    local b = type(item.getB) == "function" and tonumber(item:getB()) or 1
    local alpha = tonumber(a) or 1
    local tw, th = texBounds(tex)
    local dw, dh = tonumber(w) or tw, tonumber(h) or th
    if dw > 0 and dh > 0 and tw > 0 and th > 0 then
      local scale = math.min(dw / tw, dh / th)
      local rw, rh = tw * scale, th * scale
      local rx = (tonumber(x) or 0) + (dw - rw) * 0.5
      local ry = (tonumber(y) or 0) + (dh - rh) * 0.5
      recordDraw("DrawTextureScaledColor", tex, rx, ry, rw, rh, r, g, b, alpha)
    end
  end
  function element:DrawScriptItemIcon(scriptItem, x, y, a, w, h)
    if not scriptItem then return end
    local tex = type(scriptItem.getNormalTexture) == "function" and scriptItem:getNormalTexture() or nil
    if not tex and type(scriptItem.getIcon) == "function" then
      local icon = scriptItem:getIcon()
      if type(icon) == "string" and icon ~= "" then
        tex = getTexture("Item_" .. icon) or getTexture("media/textures/Item_" .. icon .. ".png")
      end
    end
    if not tex then return end
    local alpha = tonumber(a) or 1
    local tw, th = texBounds(tex)
    local dw, dh = tonumber(w) or tw, tonumber(h) or th
    if dw > 0 and dh > 0 and tw > 0 and th > 0 then
      local scale = math.min(dw / tw, dh / th)
      local rw, rh = tw * scale, th * scale
      local rx = (tonumber(x) or 0) + (dw - rw) * 0.5
      local ry = (tonumber(y) or 0) + (dh - rh) * 0.5
      recordDraw("DrawTextureScaledColor", tex, rx, ry, rw, rh, 1, 1, 1, alpha)
    end
  end
  return element
end

VehicleGauge = {}
function VehicleGauge.new(texture, needleX, needleY, minAngle, maxAngle)
  local gauge = UIElement.new()
  gauge:setWidth(texture:getWidth())
  gauge:setHeight(texture:getHeight())
  local length, value = 45, 0
  function gauge:setNeedleWidth(width) length = width end
  function gauge:setTexture(replacement) texture = replacement end
  function gauge:setValue(fraction) value = math.min(fraction, 1) end
  function gauge:renderNative()
    self:DrawTexture(texture, 0, 0, 1)
    local angle = math.rad(minAngle + (maxAngle - minAngle) * value)
    self:DrawLine(needleX, needleY, needleX + length * math.cos(angle),
      math.ceil(needleY + length * math.sin(angle)), 1, 0, 0, 1)
  end
  return gauge
end

do
  local byId, symbols = {}, {}
  local definitions = {}
  local symbolMethods = {__index = {
    getId = function(symbol) return symbol.id end,
    getTexturePath = function(symbol) return symbol.path end,
    getWidth = function(symbol) return symbol.width end,
    getHeight = function(symbol) return symbol.height end,
    getTab = function(symbol) return symbol.tab end,
  }}
  function definitions:addTexture(id, path, width, height, tab)
    if type(width) ~= "number" then
      tab = width
      local size = getTexture(path) and 20 or 18
      width, height = size, size
    end
    local symbol = setmetatable({id = id, path = path, width = width, height = height, tab = tab}, symbolMethods)
    symbols[#symbols + 1] = symbol
    byId[id] = symbol
  end
  function definitions:getSymbolCount() return #symbols end
  function definitions:getSymbolByIndex(index)
    local symbol = symbols[index + 1]
    if not symbol then error("Map symbol index is out of range", 2) end
    return symbol
  end
  function definitions:getSymbolById(id) return byId[id] end
  MapSymbolDefinitions = {
    instance = definitions,
    getInstance = function() return definitions end,
    Reset = function() byId, symbols = {}, {} end,
  }
end

RadialMenu = {}
do
  local fullTurn = 2 * math.pi
  local topAngle = -math.pi / 2
  local function sliceWidth(slices)
    return fullTurn / math.max(2, #slices)
  end
  local function sliceAt(slices, x, y)
    if #slices == 0 then return -1 end
    local step = sliceWidth(slices)
    local angle = math.atan(y, x) - (topAngle - step / 2)
    return math.floor((angle % fullTurn) / step)
  end

  function RadialMenu.new(x, y, innerRadius, outerRadius)
    local outer = math.max(0, tonumber(outerRadius) or 0)
    local inner = math.max(0, math.min(outer, tonumber(innerRadius) or 0))
    local element = UIElement.new({Type = "RadialMenu", x = x, y = y, width = outer * 2, height = outer * 2})
    getmetatable(element).__metatable = "RadialMenu"
    element:setAlwaysOnTop(true)
    local slices = {}
    local joypad = -1

    function element:clear() slices = {} end
    function element:addSlice(label, texture) slices[#slices + 1] = {text = label, texture = texture} end
    function element:setSliceText(index, label)
      local slice = slices[index + 1]
      if slice then slice.text = label end
    end
    function element:setSliceTexture(index, texture)
      local slice = slices[index + 1]
      if slice then slice.texture = texture end
    end
    function element:getSliceIndexFromMouse(mouseX, mouseY)
      local dx, dy = mouseX - self.width / 2, mouseY - self.height / 2
      local distanceSquared = dx * dx + dy * dy
      if distanceSquared < inner * inner or distanceSquared > outer * outer then return -1 end
      return sliceAt(slices, dx, dy)
    end
    function element:getSliceIndexFromJoypad(index)
      local stick = JoypadAxis2d and JoypadAxis2d.RightStick
      if not stick then return -1 end
      local dx, dy = stick:getValueX(index), stick:getValueY(index)
      if dx * dx + dy * dy <= 0.04 then return -1 end
      return sliceAt(slices, dx, dy)
    end
    function element:setJoypad(index) joypad = index end
    function element:wantsModalPointer() return joypad < 0 and #slices > 0 end

    function element:renderNative()
      if #slices == 0 or inner >= outer then return end
      local halfWidth, halfHeight = self.width / 2, self.height / 2
      local selected = joypad >= 0 and self:getSliceIndexFromJoypad(joypad) or
        self:getSliceIndexFromMouse(getMouseX() - self:getAbsoluteX(), getMouseY() - self:getAbsoluteY())
      local step = sliceWidth(slices)
      local gap = math.min(step / 8, 2 / outer)
      local radius = (inner + outer) / 2
      for index, slice in ipairs(slices) do
        local angle = topAngle + (index - 1) * step
        local highlighted = index == selected + 1
        if #pzre.drawList < 2000 then
          pzre.drawList[#pzre.drawList + 1] = {
            k = "sector", x = pzre.drawOriginX, y = pzre.drawOriginY, w = self.width, h = self.height,
            innerRadius = inner, startAngle = angle - step / 2 + gap, sweepAngle = step - gap * 2,
            r = highlighted and 0.27 or 0.09, g = highlighted and 0.32 or 0.11,
            b = highlighted and 0.36 or 0.13, a = highlighted and 0.92 or 0.78, clip = pzre.drawClip
          }
        end
        local texture = slice.texture
        if texture then
          local width, height = texture:getWidth(), texture:getHeight()
          if width > 0 and height > 0 then
            local scale = math.min(1, (outer - inner) * 0.7 / math.max(width, height))
            width, height = width * scale, height * scale
            recordDraw("DrawTextureScaled", texture, halfWidth + math.cos(angle) * radius - width / 2,
              halfHeight + math.sin(angle) * radius - height / 2, width, height, 1)
          end
        end
      end
      local slice = slices[selected + 1]
      if slice and slice.text and slice.text ~= "" then
        local font = UIFont.Medium
        local lineHeight = getTextManager():getFontHeight(font)
        local lines = {}
        for line in (slice.text .. "\n"):gmatch("(.-)\n") do lines[#lines + 1] = line end
        for index, line in ipairs(lines) do
          recordDraw("DrawTextCentre", font, line, halfWidth, halfHeight + (index - 1 - #lines / 2) * lineHeight,
            1, 1, 1, 1)
        end
      end
    end
    return element
  end
end
)lua";

inline constexpr char stockWidgetUi[] = R"lua(
local moodleUi, moodleOwner, moodleAnchor
local currentRoot
local sceneReplacements = setmetatable({}, {__mode = "k"})
local moodleReplacements = {}
local moodleSprites = {
  Endurance = "Status_DifficultyBreathing", Tired = "Mood_Sleepy", Hungry = "Status_Hunger",
  Panic = "Mood_Panicked", Sick = "Mood_Nauseous", Bored = "Mood_Bored", Unhappy = "Mood_Sad",
  Bleeding = "Status_Bleeding", Wet = "Status_Wet", HasACold = "Mood_Ill",
  Stress = "Mood_Stressed", Thirst = "Status_Thirst", Injured = "Status_InjuredMinor",
  Pain = "Mood_Pained", HeavyLoad = "Status_HeavyLoad", Drunk = "Mood_Drunk",
  Hyperthermia = "Status_TemperatureHot", Hypothermia = "Status_TemperatureLow",
  Windchill = "Status_Windchill", NoxiousSmell = "Mood_NoxiousSmell", FoodEaten = "Status_Hunger"
}

function UIManager.DrawTexture(texture, x, y, width, height, alpha)
  if not texture then return end
  recordDraw("DrawTextureScaled", texture, x - (pzre.drawOriginX or 0), y - (pzre.drawOriginY or 0), width, height, alpha)
end

ObjectTooltip = {}
function ObjectTooltip.new()
  local tip = { x = 0, y = 0, width = 50, height = 24, character = nil, measureOnly = false, weightOfStack = 0 }
  function tip:setX(v) self.x = tonumber(v) or 0 end
  function tip:getX() return self.x end
  function tip:setY(v) self.y = tonumber(v) or 0 end
  function tip:getY() return self.y end
  function tip:setWidth(v) self.width = tonumber(v) or 0 end
  function tip:getWidth() return self.width end
  function tip:setHeight(v) self.height = tonumber(v) or 0 end
  function tip:getHeight() return self.height end
  function tip:setCharacter(c) self.character = c end
  function tip:getCharacter() return self.character end
  function tip:setMeasureOnly(m) self.measureOnly = not not m end
  function tip:isMeasureOnly() return self.measureOnly end
  function tip:setWeightOfStack(w) self.weightOfStack = tonumber(w) or 0 end
  function tip:getWeightOfStack() return self.weightOfStack end
  function tip:getFont() return UIFont.Small end
  function tip:getLineSpacing()
    local tm = getTextManager and getTextManager()
    return (tm and tm:getFontHeight(UIFont.Small) or 14) + 2
  end
  local function measureText(font, text)
    local tm = getTextManager and getTextManager()
    local s = tostring(text or "")
    local w = tm and tm:MeasureStringX(font or UIFont.Small, s) or (#s * 8)
    return math.ceil(w * 1.25)
  end
  function tip:adjustWidth(tx, text)
    local w = (tonumber(tx) or 0) + measureText(UIFont.Small, text) + 16
    if w > self.width then self.width = w end
  end
  function tip:DrawText(font, text, x, y, r, g, b, a)
    local w = (tonumber(x) or 0) + measureText(font or UIFont.Small, text) + 16
    if w > self.width then self.width = w end
    if self.measureOnly then return end
    recordDraw("DrawText", font or UIFont.Small, tostring(text or ""), x or 0, y or 0, r or 1, g or 1, b or 1, a or 1)
  end
  function tip:DrawTextRight(font, text, x, y, r, g, b, a)
    if self.measureOnly then return end
    recordDraw("DrawTextRight", font or UIFont.Small, tostring(text or ""), x or 0, y or 0, r or 1, g or 1, b or 1, a or 1)
  end
  function tip:DrawTextCentre(font, text, x, y, r, g, b, a)
    if self.measureOnly then return end
    recordDraw("DrawTextCentre", font or UIFont.Small, tostring(text or ""), x or 0, y or 0, r or 1, g or 1, b or 1, a or 1)
  end
  function tip:DrawProgressBar(x, y, w, h, f, r, g, b, a)
    if self.measureOnly then return end
    local frac = math.max(0, math.min(1, tonumber(f) or 0))
    recordDraw("DrawTextureScaledColor", nil, x or 0, y or 0, w or 0, h or 0, 0.12, 0.12, 0.14, 0.9)
    recordDraw("DrawTextureScaledColor", nil, x or 0, y or 0, (w or 0) * frac, h or 0, r or 0.2, g or 0.8, b or 0.2, a or 1)
  end
  function tip:DrawTextureScaled(tex, x, y, w, h)
    if self.measureOnly or not tex then return end
    recordDraw("DrawTextureScaled", tex, x or 0, y or 0, w or 0, h or 0, 1)
  end
  function tip:DrawTextureScaledAspect(tex, x, y, w, h, r, g, b, a)
    if self.measureOnly or not tex then return end
    recordDraw("DrawTextureScaledColor", tex, x or 0, y or 0, w or 0, h or 0, r or 1, g or 1, b or 1, a or 1)
  end
  function tip:beginLayout()
    local layout = { items = {}, free = false }
    function layout:addItem()
      local row = { label = "", labelR = 1, labelG = 1, labelB = 1, labelA = 1, value = nil, valueR = 1, valueG = 1, valueB = 1, valueA = 1, progress = nil }
      function row:setLabel(t, r, g, b, a) self.label, self.labelR, self.labelG, self.labelB, self.labelA = tostring(t or ""), r or 1, g or 1, b or 1, a or 1 end
      function row:setValue(t, r, g, b, a) self.value, self.valueR, self.valueG, self.valueB, self.valueA = tostring(t or ""), r or 1, g or 1, b or 1, a or 1 end
      function row:setValueRight(v, hi)
        local n = tonumber(v) or 0
        self.value = string.format("%.2f", n)
        if hi then self.valueR, self.valueG, self.valueB = n >= 0 and 0.4 or 0.9, n >= 0 and 0.9 or 0.3, 0.3 end
      end
      function row:setValueRightNoPlus(v, hi) self:setValueRight(v, hi) end
      function row:setProgress(f, r, g, b, a) self.progress = { f = tonumber(f) or 0, r = r or 0.2, g = g or 0.8, b = b or 0.2, a = a or 1 } end
      layout.items[#layout.items + 1] = row
      return row
    end
    function layout:render(left, top, tooltip)
      local lh = tooltip:getLineSpacing()
      local y = tonumber(top) or 5
      local maxLabel, maxVal = 0, 0
      for _, row in ipairs(layout.items) do
        local lw = measureText(UIFont.Small, row.label)
        if lw > maxLabel then maxLabel = lw end
        if row.value then
          local vw = measureText(UIFont.Small, row.value)
          if vw > maxVal then maxVal = vw end
        elseif row.progress then
          if 76 > maxVal then maxVal = 76 end
        end
      end
      local valX = (tonumber(left) or 5) + maxLabel + 14
      local totalW = valX + maxVal + 16
      if totalW > tooltip.width then tooltip.width = totalW end
      for _, row in ipairs(layout.items) do
        if row.label ~= "" then
          tooltip:DrawText(UIFont.Small, row.label, left or 5, y, row.labelR, row.labelG, row.labelB, row.labelA)
        end
        if row.value then
          tooltip:DrawText(UIFont.Small, row.value, valX, y, row.valueR, row.valueG, row.valueB, row.valueA)
        elseif row.progress then
          tooltip:DrawProgressBar(valX, y + 3, 70, math.max(6, lh - 6), row.progress.f, row.progress.r, row.progress.g, row.progress.b, row.progress.a)
        end
        y = y + lh
      end
      return y
    end
    return layout
  end
  function tip:endLayout() end
  return tip
end

function pzre.doItemTooltip(item, tooltip)
  if not item or not tooltip then return end
  local tm = getTextManager and getTextManager()
  local lh = tooltip:getLineSpacing()
  local pad = 8
  local y = pad
  local name = (type(item.getDisplayName) == "function" and item:getDisplayName())
    or (type(item.getName) == "function" and item:getName()) or "Item"
  local nw = (tm and tm:MeasureStringX(UIFont.Small, name) or (#name * 7)) + pad * 2
  if nw > tooltip:getWidth() then tooltip:setWidth(nw) end
  tooltip:DrawText(UIFont.Small, name, pad, y, 1, 1, 1, 1)
  y = y + lh + 2
  local layout = tooltip:beginLayout()
  if type(item.getUnequippedWeight) == "function" or type(item.getActualWeight) == "function" then
    local w = type(item.getUnequippedWeight) == "function" and item:getUnequippedWeight() or item:getActualWeight()
    if tonumber(w) then
      local r = layout:addItem()
      r:setLabel("Weight:", 0.85, 0.85, 0.7, 1)
      r:setValue(string.format("%.2f", tonumber(w)), 1, 1, 1, 1)
    end
  end
  if type(item.getConditionMax) == "function" and type(item.getCondition) == "function" then
    local cm = tonumber(item:getConditionMax()) or 0
    if cm > 1 then
      local c = tonumber(item:getCondition()) or 0
      local r = layout:addItem()
      r:setLabel("Condition:", 0.85, 0.85, 0.7, 1)
      r:setProgress(c / cm, 0.2, 0.8, 0.2, 1)
    end
  end
  if type(item.getCategory) == "function" then
    local cat = item:getCategory()
    if type(cat) == "string" and cat ~= "" then
      local r = layout:addItem()
      r:setLabel("Category:", 0.85, 0.85, 0.7, 1)
      r:setValue(cat, 0.8, 0.85, 0.9, 1)
    end
  end
  y = layout:render(pad, y, tooltip)
  tooltip:endLayout(layout)
  tooltip:setHeight(y + pad)
end
)lua" R"lua(
NinePatchTexture = {}
local ninePatches = setmetatable({}, {__mode = "v"})
function NinePatchTexture.getSharedTexture(path)
  local patch = ninePatches[path]
  if patch then return patch end
  local texture = getTexture(path)
  if not texture then return nil end
  patch = {}
  function patch:render(x, y, width, height, r, g, b, a)
    local previous = #pzre.drawList
    recordDraw("DrawTextureScaledColor", texture, x - pzre.drawOriginX, y - pzre.drawOriginY,
      width, height, r or 1, g or 1, b or 1, a or 1)
    if #pzre.drawList > previous then pzre.drawList[#pzre.drawList].k = "nine-patch" end
  end
  ninePatches[path] = patch
  return patch
end

function UIManager.setSceneReplacement(widget, enabled)
  local element = type(widget) == "table" and (rawget(widget, "javaObject") or widget)
  assert(type(element) == "table" and rawget(element, "children"), "Expected an initialized UI element")
  while element.parent do element = element.parent end
  sceneReplacements[element] = enabled and true or nil
end

function UIManager.getMoodleUI(number)
  local player = getSpecificPlayer(number)
  if not player then return nil end
  if moodleOwner ~= player then
    if moodleUi then removeRoot(moodleUi) end
    moodleOwner, moodleAnchor = player, 0
    moodleUi = UIElement.new({Type = "MoodlesUI", x = 0, y = 110, width = 48, height = 1})
    getmetatable(moodleUi).__metatable = "MoodlesUI"
    moodleUi:setEnabled(false)
    for _, name in ipairs({"setVisible", "setX", "setY"}) do
      local set = moodleUi[name]
      moodleUi[name] = function(self, value)
        set(self, value)
        if currentRoot and currentRoot ~= self then moodleReplacements[currentRoot] = self end
      end
    end
    if replaceNativeUi then
      addRoot(uiScenes.world, moodleUi)
    end
    local moodleTexCache = {}
    local function cachedTex(path)
      local tex = moodleTexCache[path]
      if tex == nil then
        tex = getTexture(path) or false
        moodleTexCache[path] = tex
      end
      return tex or nil
    end
    function moodleUi:renderNative()
      local registry = Registries and Registries.MOODLE_TYPE
      if not replaceNativeUi or not registry then return end
      local visible = false
      for _, draw in ipairs(pzre.drawList) do
        if draw.replacesNativeUi and (draw.k == "model" or (draw.a or 0) > 0)
            and (draw.k == "text" or ((draw.w or 0) > 0 and (draw.h or 0) > 0)) then
          visible = true
          break
        end
      end
      if not visible then return end
      local moodles = player:getMoodles()
      local types = registry:values()
      local size, y = self:getWidth(), 0
      local base = "media/ui/moodle48_"
      local plate = cachedTex(base .. "_Moodles_BGsolid.png")
      for i = 0, types:size() - 1 do
        local kind = types:get(i)
        if moodles:getMoodleLevel(kind) > 0 then
          local sprite = moodleSprites[kind:getTranslationName()]
          local icon = sprite and cachedTex(base .. sprite .. ".png")
          if icon then
            if plate then self:DrawTextureScaled(plate, 0, y, size, size, 1) end
            self:DrawTextureScaled(icon, 0, y, size, size, 1)
            y = y + size + 10
          end
        end
      end
    end
  end
  if moodleUi:getX() == moodleAnchor then
    moodleAnchor = math.max(0, getPlayerScreenWidth(number) - moodleUi:getWidth() - 18)
    moodleUi:setX(moodleAnchor)
  end
  return moodleUi
end

MoodlesUI = {}
function MoodlesUI.getInstance() return UIManager.getMoodleUI(0) end

local healthPartSprites = {
  "hand_left", "hand_right", "lowerarm_left", "lowerarm_right", "upperarm_left", "upperarm_right",
  "chest", "abdomen", "head", "neck", "groin", "upperleg_left", "upperleg_right",
  "lowerleg_left", "lowerleg_right", "foot_left", "foot_right"
}
local healthThresholds = {
  {90, "Slight_damage"}, {80, "Very_Minor_damage"}, {70, "Minor_damage"},
  {60, "Moderate_damage"}, {50, "Severe_damage"}, {40, "Very_Severe_damage"},
  {20, "Crital_damage"}, {10, "Highly_Crital_damage"}, {0, "Terminal_damage"}
}

NewHealthPanel = NewHealthPanel or {}
function NewHealthPanel.new(x, y, character)
  local panel = UIElement.new({x = x, y = y, width = 154, height = 302})
  panel.character = character
  local function damage()
    local owner = panel.character
    return owner and owner == getSpecificPlayer(owner:getPlayerNum()) and owner:getBodyDamage() or nil
  end
  function panel:SetCharacter(owner) self.character = owner end
  function panel:getDamageStatusString()
    local body = damage()
    if not body then return "" end
    local health = body:getHealth()
    if health >= 100 then return getText("IGUI_health_ok") end
    for _, threshold in ipairs(healthThresholds) do
      if health > threshold[1] then return getText("IGUI_health_" .. threshold[2]) end
    end
    return getText("IGUI_health_Deceased")
  end
  local healthTexCache = {}
  local function cachedHealthTex(path)
    local tex = healthTexCache[path]
    if tex == nil then
      tex = getTexture(path) or false
      healthTexCache[path] = tex
    end
    return tex or nil
  end
  function panel:renderNative()
    local body = damage()
    if not body then return end
    local male = not self.character:isFemale()
    local base = "media/ui/BodyDamage/" .. (male and "male_" or "female_")
    local function drawPart(name, alpha)
      local image = cachedHealthTex(base .. name .. ".png")
      if image then self:DrawTexture(image, 0, 0, alpha or 1) end
    end
    drawPart("base")
    local parts = body:getBodyParts()
    local function wound(part, name)
      drawPart(name .. "_" .. healthPartSprites[part:getIndex() + 1])
    end
    for i = 0, parts:size() - 1 do
      local part = parts:get(i)
      if part:bandaged() then
        wound(part, part:isBandageDirty() and "bandagedirty" or "bandage")
      else
        if part:scratched() or part:isCut() then wound(part, "scratch") end
        if part:bitten() then wound(part, "bite") end
        if part:deepWounded() then wound(part, "deepwound") end
        if part:stitched() then wound(part, "stitches") end
        if part:haveGlass() then wound(part, "glass") end
        if part:isInfectedWound() then wound(part, "infection") end
      end
      if part:isSplint() then wound(part, "splint")
      elseif part:getFractureTime() > 0 then wound(part, "bones") end
    end
    local bar = cachedHealthTex("media/ui/BodyDamage/DamageBar_Vert.png")
    local fill = cachedHealthTex("media/ui/BodyDamage/DamageBar_Vert_Fill.png")
    local icon = cachedHealthTex("media/ui/Heart_On.png")
    if icon then self:DrawTexture(icon, 122, 10, 1) end
    if bar then self:DrawTexture(bar, 127, 38, 1) end
    if fill then
      local height = fill:getHeight()
      local visible = math.floor(height * math.max(0, math.min(1, body:getHealth() / 100)))
      if visible > 0 then
        local oldClip = pzre.drawClip
        local left, top = pzre.drawOriginX + 127, pzre.drawOriginY + 39
        pzre.drawClip = intersect(oldClip, {x = left, y = top + height - visible, w = fill:getWidth(), h = visible})
        self:DrawTexture(fill, 127, 39, 1)
        pzre.drawClip = oldClip
      end
    end
  end
  return panel
end

local errors = setmetatable({}, {__mode = "k"})
local beginUiProfile, finishUiProfile = pzreProfileUiStart, pzreProfileUiFinish
local function callbackOn(element, widget, name, ...)
  local fn = widget and widget[name]
  if type(fn) ~= "function" then return false end
  -- The stock base update/prerender/render are empty functions. Invoking
  -- them per element per frame only buys pcall and profiling overhead.
  if (name == "update" or name == "prerender" or name == "render") and ISUIElement and fn == ISUIElement[name] then return false end
  local started, frame, accounted, traits, queries, ticks
  if beginUiProfile then started, frame, accounted, traits, queries, ticks = beginUiProfile() end
  local ok, result = pcall(fn, widget, ...)
  if started then finishUiProfile(started, frame, name, fn, accounted, traits, queries, ticks) end
  if ok then return result end
  local prior = errors[element]
  if not prior then prior = {} errors[element] = prior end
  if prior[name] ~= result then
    prior[name] = result
    local tag = tostring((element.table and element.table.Type) or "UIElement") .. "." .. tostring(name)
    print("PZ: RE Lua UI " .. tag .. ": " .. tostring(result))
    if pzre.noteUiError then pzre.noteUiError(tag, tostring(result)) end
  end
  return false
end

local function callback(element, name, ...)
  return callbackOn(element, element.table, name, ...)
end

function pzre.beginStockUiFrame(seconds)
  if activeTextBox and not shown(activeTextBox) then focusTextBox(nil) end
  if captureElement and not shown(captureElement) then captureElement = nil end
  pzre.drawList, pzre.hitUi = {}, {}
  pzre.drawOriginX, pzre.drawOriginY, pzre.drawClip = 0, 0, nil
  moodleReplacements = {}
  frameMillis = math.max(0, seconds * 1000)
end

local function resetPointer()
  focusTextBox(nil)
  held, rightHeld, hover, captureElement = nil, nil, nil, nil
  pointerX, pointerY = nil, nil
  pressedClick, previousClickTarget = nil, nil
  pzre.beginStockUiFrame(0)
end

local function clearRoots(roots)
  for i = #roots, 1, -1 do
    rootScenes[roots[i]] = nil
    roots[i] = nil
  end
end

local pausePanel
function pzre.bindWorldScreen()
  if ISPanel then
    for _, name in ipairs({"BootstrapConnectPopup", "CreditsScreen", "ConnectToServer", "ISScoreboard"}) do
      if rawget(_G, name) == nil then
        local stub = ISPanel:derive(name)
        function stub:new(x, y, w, h)
          local o = ISPanel.new(self, x or 0, y or 0, w or 1, h or 1)
          o.background, o.drawBorder = false, false
          return o
        end
        function stub:initialise() ISPanel.initialise(self) end
        function stub:instantiate() ISPanel.instantiate(self) end
        _G[name] = stub
      end
    end
  end
  if MainScreen.instance or not ISPanel then return end
  local core = getCore()
  local panel = ISPanel:new(0, 0, core:getScreenWidth(), core:getScreenHeight())
  panel.background, panel.drawBorder, panel.inGame = false, false, true
  panel:initialise()
  panel:instantiate()
  panel.javaObject:setConsumeMouseEvents(false)
  panel:setVisible(liveUi == uiScenes.pause)
  addRoot(uiScenes.pause, panel.javaObject)
  pausePanel, MainScreen.instance = panel, panel
end

function pzre.selectStockUiScene(scene)
  local roots = assert(uiScenes[scene])
  if liveUi == uiScenes["main-menu"] and scene == "world" then clearRoots(liveUi) end
  liveUi = roots
  if pausePanel then
    if roots == uiScenes.pause then
      pausePanel:setWidth(getCore():getScreenWidth())
      pausePanel:setHeight(getCore():getScreenHeight())
    end
    pausePanel:setVisible(roots == uiScenes.pause)
  end
  resetPointer()
end

function pzre.clearStockUi()
  if pausePanel and MainScreen.instance == pausePanel then MainScreen.instance = nil end
  pausePanel = nil
  for _, roots in pairs(uiScenes) do clearRoots(roots) end
  local players = rawget(_G, "ISPlayerData")
  if type(players) == "table" then table.wipe(players) end
  inventoryViews, inventoryTooltips = {}, {}
  moodleUi, moodleOwner, moodleAnchor = nil, nil, nil
  sceneReplacements = setmetatable({}, {__mode = "k"})
  currentRoot = nil
  resetPointer()
end

function UIManager.clearArrays()
  clearRoots(liveUi)
  if liveUi == uiScenes.world then inventoryViews, inventoryTooltips = {}, {} end
  resetPointer()
end
function UIManager.setVisibleAllUI(visible)
  visibleAllUi = not not visible
  for _, root in ipairs(liveUi) do root:setVisible(visible) end
end
)lua";

inline constexpr char stockWidgetRendering[] = R"lua(
local pointerHandlers = {
  "onMouseDown", "onMouseUp", "onMouseMove", "onMouseDoubleClick",
  "onMouseDownOutside", "onMouseUpOutside", "onMouseMoveOutside",
  "onRightMouseDown", "onRightMouseUp", "onMouseWheel",
}

local function acceptsPointer(element, bounds, viewport)
  if element.consumeMouse == false then return false end
  local widget = element.table
  if widget and (widget.consumeMouseEvents == false or widget.wantMouseEvents == false
      or widget.Type == "ISToolTip" or widget.Type == "ISToolTipInv" or widget.Type == "ObjectTooltip") then
    return false
  end
  if liveUi == uiScenes.world and bounds and viewport and
      bounds.w >= viewport.w - 8 and bounds.h >= viewport.h - 8 then
    local hasBg = widget and widget.background == true
      and (not widget.backgroundColor or (tonumber(widget.backgroundColor.a) or 0) > 0.05)
    if not hasBg then return false end
  end
  return true
end

local brandTexture = nil
local childScratch = {}
local rootScratch = {}
function pzre.renderMods()
  local viewport = {x = 0, y = 0, w = getCore():getScreenWidth(), h = getCore():getScreenHeight()}
  if liveUi == uiScenes.world then UIManager.getMoodleUI(0) end
  local function paint(element, inherited, depth)
    if not visibleForPlayer(element) then
      -- Inventory UI replacements (e.g. FadedsClearViewUI) hide vanilla ISInventoryPage
      -- while reading its .backpacks; keep update() running like stock UIManager.update().
      local widget = element.table
      if type(widget) == "table" and type(widget.refreshBackpacks) == "function" then
        callback(element, "update")
      end
      return
    end
    callback(element, "update")
    local isShown, x, y = shownAbsolute(element)
    if not isShown then return end
    parentClip = inherited
    pzre.drawOriginX, pzre.drawOriginY = x + element.scrollX, y + element.scrollY
    pzre.drawClip = inherited
    -- A visible HUD can use prerender to move back on screen after a resize.
    callback(element, "prerender")
    isShown, x, y = shownAbsolute(element)
    if not isShown then return end
    local height = math.min(element.height, rawget(element, "maxDrawHeight") or element.height)
    local bounds = intersect(inherited, {x = x, y = y, w = element.width, h = height})
    local hasArea = bounds.w > 0 and bounds.h > 0
    local drawOnly = (element.width == 0 or element.height == 0) and not element.scrollChildren
      and not rawget(element, "maxDrawHeight") and inside(inherited, x, y)
    if not hasArea and not drawOnly then return end
    if hasArea and element.enabled then
      bounds.element, bounds.left, bounds.top = element, x, y
      local wantsModal = rawget(element, "wantsModalPointer")
      if wantsModal and wantsModal(element) then
        pzre.hitUi[#pzre.hitUi + 1] = {x = viewport.x, y = viewport.y, w = viewport.w, h = viewport.h,
          element = element, modal = true, bounds = bounds}
      elseif acceptsPointer(element, bounds, viewport) then
        pzre.hitUi[#pzre.hitUi + 1] = bounds
      end
    end
    local childrenClip = pzre.drawClip
    if element.scrollChildren or rawget(element, "maxDrawHeight") then childrenClip = intersect(childrenClip, bounds) end
    -- Reuse a depth-indexed scratch array to snapshot children without per-frame table allocations.
    local childCount = #element.children
    if childCount > 0 then
      local children = childScratch[depth]
      if not children then children = {} childScratch[depth] = children end
      local rawChildren = element.children
      for i = 1, childCount do children[i] = rawChildren[i] end
      local nextDepth = depth + 1
      for i = 1, childCount do
        local child = children[i]
        children[i] = nil
        if child and child.parent == element then paint(child, childrenClip, nextDepth) end
      end
    end
    parentClip = inherited
    pzre.drawOriginX, pzre.drawOriginY = x + element.scrollX, y + element.scrollY
    pzre.drawClip = childrenClip
    if hasArea then drawModel(element, x, y, element.width, element.height, bounds) end
    if rawget(element, "renderNative") then callbackOn(element, element, "renderNative") end
    callback(element, "render")
  end
  local paintedRoots = {}
  local function markReplacement(root)
    local range = paintedRoots[root]
    if not range or not shown(root) then return end
    for index = range.first, range.last do pzre.drawList[index].replacesNativeUi = true end
  end
  local function paintRoot(root)
    local first = #pzre.drawList + 1
    currentRoot = root
    paint(root, viewport, 1)
    currentRoot = nil
    if replaceNativeUi then
      paintedRoots[root] = {first = first, last = #pzre.drawList}
      if sceneReplacements[root] or (classicVanillaUi and liveUi == uiScenes.world) then markReplacement(root) end
    end
  end
  local rootCount = #liveUi
  for i = 1, rootCount do rootScratch[i] = liveUi[i] end
  for i = 1, rootCount do
    local root = rootScratch[i]
    if root ~= moodleUi and not rawget(root, "alwaysOnTop") then paintRoot(root) end
  end
  for i = 1, rootCount do
    local root = rootScratch[i]
    rootScratch[i] = nil
    if root ~= moodleUi and rawget(root, "alwaysOnTop") then paintRoot(root) end
  end
  if replaceNativeUi and liveUi == uiScenes.world and moodleUi then
    local x, y = absolute(moodleUi)
    local area = intersect(viewport, {x = x, y = y, w = moodleUi.width, h = moodleUi.height})
    if not moodleUi:isVisible() or area.w <= 0 or area.h <= 0 then
      local owned = false
      for root, donor in pairs(moodleReplacements) do
        if donor == moodleUi and paintedRoots[root] and shown(root) then
          markReplacement(root)
          owned = true
        end
      end
      if owned then
        -- The stock moodle list can be empty. The world's inventory and
        -- hotbar can still supply visible controls for the replacement.
        for number, inventory in pairs(inventoryViews) do
          markReplacement(inventory.view)
          markReplacement(inventory.pane)
          local hotbar = getPlayerHotbar and getPlayerHotbar(number)
          if hotbar then markReplacement(hotbar.javaObject) end
        end
      end
    end
  end
  if moodleUi and rootView:contains(moodleUi) then paint(moodleUi, viewport, 1) end
  pzre.drawOriginX, pzre.drawOriginY, pzre.drawClip = 0, 0, nil
  if replaceNativeUi and liveUi == uiScenes.world and visibleAllUi and showPausedMessage
      and isGamePaused() and not UIManager.isModalVisible() then
    local text, font = getText("IGUI_GamePaused"), UIFont.Small
    local manager = getTextManager()
    local width, lineHeight = manager:MeasureStringX(font, text) + 32, manager:getFontHeight(font)
    local height = math.ceil(lineHeight * 1.5)
    local x, y = math.floor(viewport.w / 2), math.floor(viewport.h / 6)
    recordDraw("DrawTextureScaledColor", nil, x - math.floor(width / 2), y - math.floor(height / 2),
      width, height, 0, 0, 0, 0.75)
    recordDraw("DrawTextCentre", font, text, x, y - math.floor(lineHeight / 2), 1, 1, 1, 1)
  end
  -- Bridge menu branding: the fork draws its main menu natively, so the :RE
  -- suffix is painted by the bridge's own UI pass while the menu is up.
  if pzre.brandMenu then
    if not brandTexture then brandTexture = getTexture("media/ui/pzre-re.png") end
    if brandTexture then
      local screenW, screenH = viewport.w, viewport.h
      if screenW and screenW > 0 and screenH and screenH > 0 then
        recordDraw("DrawTextureScaled", brandTexture,
          46 * screenW / 1920, 174 * screenH / 1080, 1100 * screenW / 1920, 350 * screenH / 1080, 1)
      end
    end
  end
end

local function targetAt(x, y)
  for i = #pzre.hitUi, 1, -1 do
    local hit = pzre.hitUi[i]
    if inside(hit, x, y) and hit.element.enabled and shown(hit.element) then
      return hit.element, hit.modal and not inside(hit.bounds, x, y)
    end
  end
end

function pzre.clickUi(x, y, phase, wheel)
  if captureElement and not shown(captureElement) then captureElement = nil end
  local dx, dy = x - (pointerX or x), y - (pointerY or y)
  pointerX, pointerY = x, y
  local over, outside
  if phase ~= "leave" and phase ~= "cancel" then over, outside = targetAt(x, y) end
  if phase == "leave" or phase == "cancel" or phase == "wheel" or phase == "rightDown" or phase == "rightUp" then
    pressedClick, previousClickTarget = nil, nil
  else
    if outside or over ~= previousClickTarget then previousClickTarget = nil end
    if pressedClick and (outside or over ~= held or math.abs(x - pressedClick.x) > 5 or math.abs(y - pressedClick.y) > 5) then
      pressedClick = nil
    end
  end
  if phase == "move" or phase == "leave" then
    if hover and hover ~= over then callback(hover, "onMouseMoveOutside", dx, dy) end
    local target = captureElement or held or over
    if target and shown(target) and (target == over or target ~= hover) then
      callback(target, target == over and "onMouseMove" or "onMouseMoveOutside", dx, dy)
    end
    hover = over
    if phase == "leave" then pointerX, pointerY = nil, nil end
    return target ~= nil
  end
  if phase == "wheel" then
    while over do
      if callback(over, "onMouseWheel", wheel) then return true end
      over = over.parent
    end
    return false
  end
  local recipient, method
  if phase == "down" or phase == "doubleClick" or phase == "rightDown" then
    recipient = captureElement or over
    -- Match stock UIManager: clicking outside an open context menu notifies onMouseDownOutside so it closes.
    for i = #liveUi, 1, -1 do
      local root = liveUi[i]
      if root ~= recipient and root.table and root.table.Type == "ISContextMenu" and shown(root) then
        local ancestor = recipient
        local insideRoot = false
        while ancestor do
          if ancestor == root then insideRoot = true break end
          ancestor = ancestor.parent
        end
        if not insideRoot then
          local left, top = absolute(root)
          callback(root, "onMouseDownOutside", x - left, y - top)
        end
      end
    end
    if phase ~= "rightDown" then
      local insideTarget = recipient and recipient == over and not outside and recipient.enabled
      local doubleClick = phase == "doubleClick" and insideTarget and previousClickTarget == recipient
        and recipient.table and type(recipient.table.onMouseDoubleClick) == "function"
      previousClickTarget = nil
      -- Win32 reports a double-click instead of the second down. Keep its release
      -- on the same element and leave unhandled gestures on the ordinary path.
      pressedClick = insideTarget and not doubleClick and {x = x, y = y} or nil
      held = recipient
      method = doubleClick and "onMouseDoubleClick"
        or (outside and recipient == over and "onMouseDownOutside" or "onMouseDown")
      if recipient and rawget(recipient, "clickTextInput") then
        local left = absolute(recipient)
        recipient:clickTextInput(x - left)
      else
        focusTextBox(nil)
      end
    else rightHeld, method = recipient, "onRightMouseDown" end
  elseif phase == "up" or phase == "cancel" then
    recipient, held = held, nil
    if phase == "up" and recipient and captureElement == recipient and (dx ~= 0 or dy ~= 0) and shown(recipient) then
      -- A button-up can carry a newer coordinate than the last motion message.
      callback(recipient, recipient == over and "onMouseMove" or "onMouseMoveOutside", dx, dy)
    end
    previousClickTarget = pressedClick and recipient or nil
    pressedClick = nil
    method = phase == "up" and recipient == over and not outside and "onMouseUp" or "onMouseUpOutside"
    if phase == "up" and recipient and over and recipient ~= over and not outside and
        ISMouseDrag and ISMouseDrag.dragging then
      -- The destination needs the drag payload before the source runs its release cleanup.
      local drop = over
      while drop and shown(drop) do
        local left, top = absolute(drop)
        local payload = ISMouseDrag.dragging
        if callback(drop, "onMouseUp", x - left, y - top) or ISMouseDrag.dragging ~= payload then break end
        drop = drop.parent
      end
    end
    if phase == "cancel" then
      if rightHeld and shown(rightHeld) then
        local left, top = absolute(rightHeld)
        callback(rightHeld, "onRightMouseUpOutside", x - left, y - top)
      end
      rightHeld, captureElement = nil, nil
    end
  elseif phase == "rightUp" then
    recipient, rightHeld = rightHeld, nil
    method = recipient == over and not outside and "onRightMouseUp" or "onRightMouseUpOutside"
  end
  if recipient and shown(recipient) then
    local left, top = absolute(recipient)
    callback(recipient, method, x - left, y - top)
    pzre.lastClick = tostring((recipient.table and recipient.table.Type) or "UIElement")
    if phase ~= "cancel" then return true end
  elseif phase == "up" then
    pzre.lastClick = string.format("miss %d,%d hits=%d over=%s", x, y, #pzre.hitUi,
      over and tostring((over.table and over.table.Type) or "UIElement") or "nil")
  end
  if phase == "cancel" then
    pointerX, pointerY, hover = nil, nil, nil
  end
  return false
end

function pzre.worldRightClick(x, y)
  if liveUi ~= uiScenes.world then return false end
  if not ISContextMenu or type(ISContextMenu.get) ~= "function" then
    pcall(require, "ISUI/ISContextMenu")
  end
  if not ISWorldObjectContextMenu or type(ISWorldObjectContextMenu.createMenu) ~= "function" then
    pcall(require, "ISUI/ISWorldObjectContextMenu")
  end
  local player = getSpecificPlayer and getSpecificPlayer(0) or nil
  if not player then return false end
  local worldObjects = {}
  local seen = {}
  local cell = getCell and getCell() or nil
  local px = math.floor(player:getX() or 0)
  local py = math.floor(player:getY() or 0)
  local pz = math.floor(player:getZ() or 0)
  if cell and cell.getGridSquare then
    for dx = -1, 1 do
      for dy = -1, 1 do
        local sq = cell:getGridSquare(px + dx, py + dy, pz)
        if sq and sq.getObjects then
          local objs = sq:getObjects()
          if objs and objs.size then
            for i = 0, objs:size() - 1 do
              local obj = objs:get(i)
              if obj and not seen[obj] then
                seen[obj] = true
                worldObjects[#worldObjects + 1] = obj
              end
            end
          end
        end
      end
    end
  end
  if ISWorldObjectContextMenu and type(ISWorldObjectContextMenu.createMenu) == "function" then
    local ok, menu = pcall(ISWorldObjectContextMenu.createMenu, 0, worldObjects, x, y, false)
    if not ok then
      if pzre.noteUiError then pzre.noteUiError("WorldContextMenu", tostring(menu)) end
    elseif menu then
      return true
    end
  end
  if ISContextMenu and type(ISContextMenu.get) == "function" then
    local ok, menu = pcall(ISContextMenu.get, 0, x, y)
    if not ok then
      if pzre.noteUiError then pzre.noteUiError("ISContextMenu.get", tostring(menu)) end
      return false
    end
    if menu then
      if Events and Events.OnPreFillWorldObjectContextMenu then
        pcall(triggerEvent, "OnPreFillWorldObjectContextMenu", 0, menu, worldObjects, false)
      end
      if Events and Events.OnFillWorldObjectContextMenu then
        pcall(triggerEvent, "OnFillWorldObjectContextMenu", 0, menu, worldObjects, false)
      end
      if Events and Events.OnPostFillWorldObjectContextMenu then
        pcall(triggerEvent, "OnPostFillWorldObjectContextMenu", 0, menu, worldObjects, false)
      end
      if menu.numOptions and menu.numOptions <= 1 then
        menu:setVisible(false)
        return false
      end
      return true
    end
  end
  return false
end
)lua";
}
