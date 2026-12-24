if not rawget(_G, "FadedJavaLoaderBridge") then
    require "FadedJavaLoaderBridge/FJLBridge_Shared"
end
local bridge = FadedJavaLoaderBridge
if not bridge or not bridge.isAvailable or not bridge.setAvailabilityListener then return end
if bridge.isSafeMode and bridge.isSafeMode() then return end

-- Keep the native version button and integrity diagnostics under vanilla control.
-- The FJL badge is additional information and must not replace those diagnostics.
if bridge._watermarkInstalled then return end
require "ISUI/ISImage"
if not ISImage or not ISImage.derive then return end

local DEFAULT_TEXTURE_PATH =
    "media/ui/FadedJavaLoaderBridge/FJL_Online_Watermark.png"
local LISTENER_KEY = "main-menu-active-watermark"
local BASE_WIDTH = 300
local BASE_MARGIN = 24
local BASE_CONTROL_GAP = 12
local WATERMARK_ALPHA = 0.62
local PULSE_REGION = {
    x = 0.75, y = 0.32, width = 0.18, height = 0.25,
    points = {{0, 0.58}, {0.24, 0.52}, {0.34, 0.05}, {0.39, 0.95},
        {0.46, 0.40}, {0.51, 0.56}, {0.57, 0.49}, {0.62, 0.56}, {1, 0.55}}
}

local FJLActiveWatermark = ISImage:derive("FJLActiveWatermark")

local function clampedUiScale()
    local screenHeight = math.max(1, getCore():getScreenHeight())
    return math.max(0.80, math.min(1.35, screenHeight / 1080))
end

local function reserveSpaceAbove(control, currentBottom, gap)
    if control and control.getY then
        return math.min(currentBottom, control:getY() - gap)
    end
    return currentBottom
end

function FJLActiveWatermark:shouldDraw()
    local screen = MainScreen and MainScreen.instance or nil
    if not bridge.isAvailable()
            or not screen
            or screen ~= self.parent
            or screen.inGame then
        return false
    end
    return screen.bottomPanel and screen.bottomPanel:getIsVisible()
end

function FJLActiveWatermark:updateSafeLayout()
    local screen = self.parent
    if not screen then
        return
    end

    local scale = clampedUiScale()
    local textureWidth, textureHeight = self.texture:getWidth(), self.texture:getHeight()
    if textureWidth > 0 and textureHeight > 0 then
        self.textureAspect = textureHeight / textureWidth
    end
    local width = math.floor(BASE_WIDTH * scale + 0.5)
    local height = math.max(1, math.floor(width * self.textureAspect + 0.5))
    local margin = math.floor(BASE_MARGIN * scale + 0.5)
    local gap = math.floor(BASE_CONTROL_GAP * scale + 0.5)
    local safeBottom = screen:getHeight() - margin

    -- Project Zomboid owns the literal lower-right corner. Lift the emblem above
    -- its Report Bug / Terms / mod-detail / Lua-reset control stack.
    safeBottom = reserveSpaceAbove(screen.reportBug, safeBottom, gap)
    safeBottom = reserveSpaceAbove(screen.modListDetail, safeBottom, gap)
    safeBottom = reserveSpaceAbove(screen.termsOfService, safeBottom, gap)
    safeBottom = reserveSpaceAbove(screen.resetLua, safeBottom, gap)

    self:setWidth(width)
    self:setHeight(height)
    self:setX(math.max(margin, screen:getWidth() - width - margin))
    self:setY(math.max(margin, safeBottom - height))
end

-- Use the approved monitor bounds; a replacement texture may supply its own region.
function FJLActiveWatermark:drawPulse()
    local region = bridge._watermarkPulseRegion or PULSE_REGION
    if not region or self.pulseDisabled or not self.drawLine or type(getTimestampMs) ~= "function" then return end
    local x, y = region.x * self:getWidth(), region.y * self:getHeight()
    local width, height = region.width * self:getWidth(), region.height * self:getHeight()
    local phase = (getTimestampMs() % 1800) / 1800
    local points = region.points or {{0, 0.5}, {0.25, 0.5}, {0.34, 0.12}, {0.45, 0.88}, {0.56, 0.5}, {1, 0.5}}
    local function pulseY(at)
        for i = 2, #points do
            local a, b = points[i - 1], points[i]
            if at <= b[1] then
                return a[2] + (b[2] - a[2]) * (at - a[1]) / (b[1] - a[1])
            end
        end
        return 0.5
    end
    for i = 0, 39 do
        local a, b = i / 40, (i + 1) / 40
        local trail = (phase - (a + b) / 2 + 1) % 1
        local alpha = trail < 0.28 and (1 - trail / 0.28) or 0
        local x1, y1 = x + a * width, y + pulseY(a) * height
        local x2, y2 = x + b * width, y + pulseY(b) * height
        if alpha > 0 then
            self:drawLine(nil, x1, y1, x2, y2, 4, alpha * 0.18, 0.65, 0.12, 1)
        end
        self:drawLine(nil, x1, y1, x2, y2, 1.5, 0.25 + alpha * 0.70, 0.78, 0.30, 1)
    end
end

function FJLActiveWatermark:prerender()
    if not self:shouldDraw() then
        return
    end
    self:updateSafeLayout()
    ISImage.prerender(self)
    local ok, err = pcall(self.drawPulse, self)
    if not ok then
        self.pulseDisabled = true
        print("[FadedJavaLoaderBridge] menu pulse unavailable: " .. tostring(err))
    end
end

function FJLActiveWatermark:new(texture)
    local aspect = texture:getWidth() > 0 and texture:getHeight() / texture:getWidth() or (1 / 3)
    local o = ISImage.new(self, 0, 0, BASE_WIDTH, BASE_WIDTH * aspect, texture)
    o.textureAspect = aspect
    o._fjlOnlineBadge = true
    o.autoScale = true
    o.backgroundColor.a = WATERMARK_ALPHA
    o.anchorLeft = false
    o.anchorRight = true
    o.anchorTop = false
    o.anchorBottom = true
    o.wantMouseEvents = false
    return o
end

local missingTextureWasLogged = false

local function installMainMenuWatermark()
    local screen = MainScreen and MainScreen.instance or nil
    if not screen or screen.inGame or not bridge.isAvailable() then
        return
    end
    local previous = screen.fjlActiveWatermark
    if previous and previous._fjlOnlineBadge then
        return
    end

    local path = bridge._watermarkTexturePath or DEFAULT_TEXTURE_PATH
    local texture = getTexture(path)
    if not texture then
        if not missingTextureWasLogged then
            print("[FadedJavaLoaderBridge] active watermark texture is missing: "
                .. path)
            missingTextureWasLogged = true
        end
        return
    end

    local watermark = FJLActiveWatermark:new(texture)
    watermark:initialise()
    watermark:setWantMouseEvents(false)
    if previous then
        -- Bridge 0.5.7 can install its old skull before this callback. Its event
        -- checks this same field, so replacing it once also makes that event harmless.
        screen:removeChild(previous)
    end
    screen:addChild(watermark)
    screen.fjlActiveWatermark = watermark
    print("[FadedJavaLoaderBridge] FJL-active main-menu watermark installed")
end

local installErrorWasLogged = false
local function safelyInstallMainMenuWatermark()
    local ok, err = pcall(installMainMenuWatermark)
    if not ok and not installErrorWasLogged then
        print("[FadedJavaLoaderBridge] menu watermark unavailable: " .. tostring(err))
        installErrorWasLogged = true
    end
end

-- The embedded and optional copies share the same bridge table in each Lua environment.
-- Keep both the panel and event registration unique; ResetLua creates a fresh table.
Events.OnMainMenuEnter.Add(safelyInstallMainMenuWatermark)
bridge._watermarkInstalled = true
bridge.setAvailabilityListener(
    LISTENER_KEY,
    safelyInstallMainMenuWatermark
)
