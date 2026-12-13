-- For disposable windowless fixtures only. Do not use as a saved mod.
local function check(name, fn)
    local ok, detail=pcall(fn)
    print("PZRE-COVERAGE "..name.." "..(ok and "ok " or "fail ")..tostring(detail or ""))
end

check("properties",function()
    local count=0
    for key,value in pairs(IsoPropertyType) do
        if type(value)=="userdata" then
            local name=value:getName()
            assert(value:isProperty(name) and IsoPropertyType.lookup(name)==value,key)
            count=count+1
        end
    end
    assert(count>=239 and IsoPropertyType.FITS_BENEATH_COUNTERTOP:getName()=="FitsBeneathCountertop")
    return count
end)
local function checkSpriteRegistry()
    local map=getSpriteManager(""):getNamedMap()
    local copy=transformIntoKahluaTable(map)
    local key,sprite=next(copy)
    assert(key and sprite,"no named sprites")
    assert(sprite:getName()==key,key.." name mismatch")
    assert(map:get(key)==sprite and map:containsKey(key) and copy~=map,"map conversion")
    assert(getSprite(key)==sprite and getSpriteManager(""):getSprite(key)==sprite)
    local props=sprite:getProperties()
    assert(props:has(IsoPropertyType.WINDOW_N)==props:has("windowN"))
    local manager=getSpriteManager("")
    local test=assert(manager:AddSprite("workshop_probe",380200012))
    assert(test==manager:getSprite(380200012) and map:get("workshop_probe")==test)
    test:getProperties():set(IsoPropertyType.WINDOW_N)
    assert(test:getProperties():has("windowN"))
    check("vitals",function()
        local player=getPlayer()
        local stats=player:getStats()
        assert(stats:getFatigue()==stats:get(CharacterStat.FATIGUE))
        assert(stats:getEndurance()==stats:get(CharacterStat.ENDURANCE))
        assert(stats:getHunger()==stats:get(CharacterStat.HUNGER))
        local t=player:getTimeSinceLastSmoke()
        assert(t>=0 and t<=10)
        assert(CharacterTrait.get(ResourceLocation.of("base:out_of_shape"))==CharacterTrait.OUT_OF_SHAPE)
        return "legacy and B42 stats, smoke timer "..t
    end)
    check("boundaries",function()
        -- Headless mode has no terrain. Drive the installed edge queries with
        -- a pair of tiles and the actual mutable property container above.
        local obj=setmetatable({getProperties=function() return test:getProperties() end},
            {__index=__classmetatables.IsoObject.__index})
        local function cell(x,y,z,items)
            local list={size=function() return #items end,get=function(_,i) return items[i+1] end}
            return setmetatable({getX=function() return x end,getY=function() return y end,
                getZ=function() return z end,getObjects=function() return list end},
                {__index=__classmetatables.IsoGridSquare.__index})
        end
        local here,north,west=cell(1,1,0,{obj}),cell(1,0,0,{}),cell(0,1,0,{})
        assert(obj:isWindow() and obj:getNorth() and not obj:isDoor())
        assert(here:getWindowTo(north)==obj and north:getWindowTo(here)==obj)
        assert(not here:isWindowTo(west) and not here:isDoorTo(north))
        assert(not here:getWindowTo(here) and not here:getWindowTo(cell(1,0,1,{})))
        assert(not here:getWindowTo(cell(0,0,0,{})) and not here:getWindowTo(nil))
        local props=test:getProperties()
        for _,key in ipairs({"doorW","HoppableW","TallHoppableN","WindowW"}) do props:set(key) end
        assert(west:getDoorTo(here)==obj and not here:isDoorTo(north))
        assert(here:getHoppableTo(west)==obj and north:getWallHoppableTo(here)==obj)
        assert(here:getWindowFrameTo(west)==obj and not here:getWindowTo(west))
        assert(not here:getHoppableThumpableTo(west))
        props:set("IsThumpable")
        assert(west:getHoppableThumpableTo(here)==obj)
        assert(not here:getWindowTo(north) and here:getWindowThumpableTo(north)==obj)
        return "fixture tiles with native sprite properties"
    end)
    return key
end
check("item",function()
    local item=assert(getScriptManager():FindItem("Base.Hammer"))
    local old=assert(item:getDisplayName())
    item:DoParam("DisplayName = Test tool")
    assert(item:getDisplayName()=="Test tool")
    assert(ScriptManager.instance:getItem("Hammer"):getDisplayName()=="Test tool")
    item:DoParam("DisplayName = "..old)
    assert(item:getDisplayName()==old)
    return "override and restore"
end)

local checked=false
Events.OnTick.Add(function()
    local p=getPlayer()
    if checked or not p then return end
    checked=true
    check("sprite registry",checkSpriteRegistry)
    check("map panel",function()
        local panel=UIWorldMap.new({x=10,y=12,width=50,height=80})
        assert(panel:getWidth()==50 and panel:getHeight()==80)
        panel:setWidth(107)
        panel:setHeight(42)
        panel:setVisible(false)
        assert(panel:getWidth()==107 and panel:getHeight()==42 and not panel:isVisible())
        assert(MainScreen.instance and MainScreen.instance.inGame)
        local parent=MainScreen.instance
        local child=ISPanel:new(1,1,15,15)
        child:initialise()
        child:instantiate()
        parent:addChild(child)
        assert(child.parent==parent and parent.children[child.ID]==child)
        parent:removeChild(child)
        assert(parent.children[child.ID]==nil)
        local symbols=MapSymbolDefinitions.getInstance()
        local symbol=assert(symbols:getSymbolById("ArrowNorth"))
        assert(symbol:getTab()=="Locations" and symbols:getSymbolCount()>=91)
        return "widget size, visibility, stock symbols and pause panel children"
    end)
    check("player",function()
        local worn=p:getWornItems()
        assert(worn:isEmpty()==(worn:size()==0))
        assert(type(p:getZombieKills())=="number" and p:getZombieKills()>=0)
        assert(p:getInventoryWeight()==p:getInventory():getContentsWeight())
        assert(p:isFemale()==p:getDescriptor():isFemale())
        return p:getZombieKills().." kills, "..p:getInventoryWeight().." carried"
    end)
    check("climate",function()
        assert(getGameTime():getMultiplier()==1)
        local cm=getClimateManager()
        local light=cm:getDayLightStrength()
        assert(light>=0 and light<=1)
        return cm:getTemperature().." C, daylight "..light
    end)
    local sq=p:getSquare()
    if not sq then print("PZRE-COVERAGE terrain unavailable") return end
    print("PZRE-COVERAGE terrain loaded "..sq:getX()..","..sq:getY())
end)
