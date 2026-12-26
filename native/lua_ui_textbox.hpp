#pragma once

namespace pzre {
inline constexpr char stockTextEntry[] = R"lua(
local activeTextBox
local function textLength(text) return utf8.len(text) or 0 end
local function textPrefix(text, length)
  local after = utf8.offset(text, length + 1)
  return after and text:sub(1, after - 1) or text
end
local function setTextCursor(box, position, select)
  box.cursor = math.max(0, math.min(textLength(box.value), math.floor(position)))
  if not select then box.selection = box.cursor end
end
local function notifyTextBox(box, name)
  local owner = box.table
  if owner and type(owner[name]) == "function" then owner[name](owner) end
end
local function focusTextBox(box)
  local previous = activeTextBox
  if previous == box then return end
  activeTextBox = box
  setTextInputActive(box ~= nil)
  if previous then notifyTextBox(previous, "onLostFocus") end
end

local function replaceTextSelection(box, insertion)
  local first, last = math.min(box.cursor, box.selection), math.max(box.cursor, box.selection)
  local prefix = textPrefix(box.value, first)
  local suffix = box.value:sub(#textPrefix(box.value, last) + 1)
  local limit = box.maxTextLength >= 0 and box.maxTextLength or 2000
  insertion = textPrefix(insertion, math.max(0, limit - textLength(prefix) - textLength(suffix)))
  local edited = prefix .. insertion .. suffix
  if box.multipleLine and box.maxLines > 0 then
    local _, breaks = edited:gsub("\n", "")
    if breaks >= box.maxLines then return end
  end
  local changed = box.value ~= edited
  box.value = edited
  setTextCursor(box, first + textLength(insertion))
  if changed then notifyTextBox(box, "onTextChange") end
end

function pzre.editTextInput(text, keys)
  local box = activeTextBox
  if not box then return end
  local ignoreText = box.ignoreNext
  box.ignoreNext = false
  local ctrl, shift = isCtrlKeyDown(), isShiftKeyDown()
  for _, key in ipairs(keys) do
    if activeTextBox ~= box then return end
    local selected = box.selection ~= box.cursor
    if key == Keyboard.KEY_ESCAPE then
      box:unfocus()
    elseif key == Keyboard.KEY_A and ctrl and box.selectable then
      box:selectAll()
    elseif key == Keyboard.KEY_LEFT or key == Keyboard.KEY_RIGHT then
      local left = key == Keyboard.KEY_LEFT
      local nextPosition = box.cursor + (left and -1 or 1)
      if selected and not shift then
        nextPosition = left and math.min(box.cursor, box.selection) or math.max(box.cursor, box.selection)
      end
      setTextCursor(box, nextPosition, shift and box.selectable)
    elseif key == Keyboard.KEY_HOME or key == Keyboard.KEY_END then
      setTextCursor(box, key == Keyboard.KEY_HOME and 0 or textLength(box.value), shift and box.selectable)
    elseif key == Keyboard.KEY_UP or key == Keyboard.KEY_DOWN then
      notifyTextBox(box, key == Keyboard.KEY_UP and "onPressUp" or "onPressDown")
    elseif key == Keyboard.KEY_RETURN or key == Keyboard.KEY_NUMPADENTER then
      if box.editable and box.multipleLine then replaceTextSelection(box, "\n")
      else notifyTextBox(box, "onCommandEntered") end
    elseif box.editable and (key == Keyboard.KEY_BACK or key == Keyboard.KEY_DELETE) then
      if not selected then
        setTextCursor(box, box.cursor + (key == Keyboard.KEY_BACK and -1 or 1), true)
      end
      replaceTextSelection(box, "")
    end
  end
  if activeTextBox ~= box or not box.editable or ignoreText or text == "" then return end
  text = text:gsub("[%z\1-\31\127]", "")
  if box.onlyNumbers then text = text:gsub("%D", "") end
  if box.onlyText then text = text:gsub("%d", "") end
  if box.forceUpperCase then text = text:upper() end
  if text ~= "" then replaceTextSelection(box, text) end
end

local function textBoxRender(box)
  local focused = box:isFocused()
  local value = box:getText()
  local placeholder = value == "" and not focused
  if placeholder then value = box.placeholder or "" end
  local hasFrame = box.frame and box.frameAlpha > 0
  if not focused and value == "" and not hasFrame then
    return
  end
  local manager = getTextManager()
  local height = manager:getFontHeight(box.font)
  local color = placeholder and box.placeholderColor or box.textColor
  if hasFrame then
    local a = box.frameAlpha
    box:DrawTextureScaledColor(nil, 0, 0, box.width, 1, 0.45, 0.45, 0.45, a)
    box:DrawTextureScaledColor(nil, 0, box.height - 1, box.width, 1, 0.45, 0.45, 0.45, a)
    box:DrawTextureScaledColor(nil, 0, 0, 1, box.height, 0.45, 0.45, 0.45, a)
    box:DrawTextureScaledColor(nil, box.width - 1, 0, 1, box.height, 0.45, 0.45, 0.45, a)
  end
  local inset = 4
  local caretSpace = box.width - inset * 2 - (box.clearButton and height or 0)
  -- Fast path for unfocused single-line textboxes (most UI labels/fields): no table allocations or cursor measure.
  if not focused and not value:find("\n", 1, true) then
    box.textScroll = 0
    if value ~= "" then
      box:setStencilRect(inset, 0, math.max(0, caretSpace), box.height)
      local x = inset
      if box.centered then x = math.max(x, (box.width - manager:MeasureStringX(box.font, value)) / 2) end
      local y = math.max(0, (box.height - height) / 2)
      box:DrawText(box.font, value, x, y, table.unpack(color))
      box:clearStencilRect()
    end
    if box.clearButton and box.value ~= "" then
      box:DrawText(box.font, "x", box.width - height, (box.height - height) / 2, table.unpack(box.textColor))
    end
    return
  end
  local rows, offset = {}, 0
  for row in string.gmatch(value .. "\n", "([^\n]*)\n") do
    rows[#rows + 1] = { text = row, offset = offset }
    offset = offset + textLength(row) + 1
  end
  local cursorLine = 1
  for index = 2, #rows do
    if rows[index].offset > box.cursor then break end
    cursorLine = index
  end
  local visible = math.max(1, (box.height - inset * 2) // math.max(1, height))
  local firstLine = math.max(1, cursorLine - visible + 1)
  local advance = 0
  local scroll = 0
  if focused then
    local cursorText = rows[cursorLine]
    advance = manager:MeasureStringX(box.font, textPrefix(cursorText.text, math.max(0, box.cursor - cursorText.offset)))
    scroll = math.max(0, advance - caretSpace + 1)
  end
  box.textScroll = scroll
  box:setStencilRect(inset, 0, math.max(0, caretSpace), box.height)
  for index = firstLine, math.min(#rows, firstLine + visible - 1) do
    local line = rows[index]
    local x = inset - scroll
    if box.centered then x = math.max(x, (box.width - manager:MeasureStringX(box.font, line.text)) / 2) end
    local y = (#rows == 1 and math.max(0, (box.height - height) / 2) or inset + (index - firstLine) * height)
    if focused then
      local first = math.max(0, math.min(box.cursor, box.selection) - line.offset)
      local last = math.min(textLength(line.text), math.max(box.cursor, box.selection) - line.offset)
      if last > first then
        local left = manager:MeasureStringX(box.font, textPrefix(line.text, first))
        local right = manager:MeasureStringX(box.font, textPrefix(line.text, last))
        box:DrawTextureScaledColor(nil, x + left, y, right - left, height, 0.22, 0.38, 0.60, 0.8)
      end
    end
    box:DrawText(box.font, line.text, x, y, table.unpack(color))
    if index == cursorLine and focused and box.editable then
      box:DrawTextureScaledColor(nil, x + advance, y, 1, height, table.unpack(box.textColor))
    end
  end
  box:clearStencilRect()
  if box.clearButton and box.value ~= "" then
    box:DrawText(box.font, "x", box.width - height, (box.height - height) / 2, table.unpack(box.textColor))
  end
end

UITextBox2 = {}
function UITextBox2.new(font, x, y, width, height, text, centered)
  local box = UIElement.new({x = x, y = y, width = width, height = height})
  box.value, box.font, box.centered = tostring(text or ""), font, not not centered
  box.cursor, box.selection = textLength(box.value), textLength(box.value)
  box.editable, box.selectable, box.multipleLine = false, true, false
  box.masked, box.clearButton, box.frame = false, false, false
  box.onlyNumbers, box.onlyText, box.forceUpperCase, box.ignoreNext = false, false, false, false
  box.maxTextLength, box.maxLines, box.frameAlpha = -1, 1, 1
  box.textScroll = 0
  box.placeholder, box.textColor, box.placeholderColor = "", {1, 1, 1, 1}, {0.6, 0.6, 0.6, 1}
  for property, methods in pairs({
    editable = {"setEditable", "isEditable"}, selectable = {"setSelectable", "isSelectable"},
    multipleLine = {"setMultipleLine", "isMultipleLine"}, clearButton = {"setClearButton", "hasClearButton"},
    masked = {"setMasked", "isMasked"}, frame = {"setHasFrame", "getHasFrame"},
    maxLines = {"setMaxLines", "getMaxLines"}, frameAlpha = {"setFrameAlpha", "getFrameAlpha"},
    placeholder = {"setPlaceholderText", "getPlaceholderText"},
  }) do
    box[methods[1]] = function(self, value) self[property] = value end
    box[methods[2]] = function(self) return self[property] end
  end
  function box:setFont(font) self.font = font end
  function box:setMaxTextLength(length) self.maxTextLength = length end
  function box:setOnlyNumbers(enabled) self.onlyNumbers = not not enabled end
  function box:setOnlyText(enabled) self.onlyText = not not enabled end
  function box:setForceUpperCase(enabled) self.forceUpperCase = not not enabled end
  function box:setTextRGBA(...) self.textColor = {...} end
  function box:setPlaceholderTextRGBA(...) self.placeholderColor = {...} end
  function box:focus() if self.editable or self.selectable then focusTextBox(self) end end
  function box:unfocus() if self:isFocused() then focusTextBox(nil) end end
  function box:isFocused() return activeTextBox == self end
  function box:ignoreFirstInput() self.ignoreNext = true end
  function box:getInternalText() return self.value end
  function box:getText() return self.masked and string.rep("*", textLength(self.value)) or self.value end
  function box:SetText(value)
    self.value = tostring(value or "")
    setTextCursor(self, textLength(self.value))
  end
  function box:clearInput()
    self:selectAll()
    replaceTextSelection(self, "")
  end
  function box:getCursorPos() return self.cursor end
  function box:setCursorPos(position) setTextCursor(self, position) end
  function box:selectAll() self.cursor, self.selection = textLength(self.value), 0 end
  function box:clickTextInput(relativeX)
    self:focus()
    local manager = getTextManager()
    if self.clearButton and relativeX >= self.width - manager:getFontHeight(self.font) then
      if self.editable then self:clearInput() end
      return
    end
    local value = self:getText()
    if self.multipleLine then return end
    local target = relativeX - 4 + (self.textScroll or 0)
    local low, high = 0, textLength(value)
    while low < high do
      local middle = (low + high) // 2
      local width = manager:MeasureStringX(self.font, textPrefix(value, middle))
      if width < target then low = middle + 1 else high = middle end
    end
    setTextCursor(self, low, isShiftKeyDown() and self.selectable)
  end
  box.renderNative = textBoxRender
  return box
end
)lua";
}
