-- No container edits. Only the measured player's equipment is granted.
local function log(s) print("ARMOR-FIELD "..s) end
local count,found=0,0
Events.OnFillContainer.Add(function(room,kind,container)
    local list=container:getItems()
    count=count+1
    for i=0,list:size()-1 do
        local id=list:get(i):getFullType()
        if id:sub(1,9)=="Base.APK_" then
            found=found+1
            log("loot "..room.." "..kind.." "..id)
        end
    end
end)
local frames,gear,started=0,{},false
local function check(name,fn)
    local ok,value=pcall(fn)
    log((ok and "ok " or "fail ")..name.." "..tostring(value))
end
local function equip(p,key)
    local item=assert(p:getInventory():AddItem("Base.APK_"..key),key)
    p:setWornItem(APRoom.slot(item),item)
    assert(p:getWornItems():contains(item),key)
    gear[key]=item
    return item
end
local function status(p)
    local body=p:getBodyDamage()
    local parts=body:getBodyParts()
    local hurt=""
    for i=0,parts:size()-1 do
        local part=parts:get(i)
        if part:bitten() or part:scratched() or part:isCut() then hurt=hurt.." "..i end
    end
    local wear=""
    for key,item in pairs(gear) do
        wear=wear.." "..key.."="..item:getCondition().."/"..item:getConditionMax()
    end
    log("tick="..frames.." hp="..body:getHealth().." hurt="..hurt.." gear="..wear.." fills="..count.." drops="..found)
end
Events.OnTick.Add(function()
    local p=getPlayer()
    if not p then return end
    if not started and math.abs(p:getX()-8071.5)<2 and math.abs(p:getY()-11711.5)<2 then
        started=true
        check("bindings",function()
            local dir=p:getDir()
            assert(dir and dir:ordinal()>=0 and dir:ordinal()<8)
            assert(not p:isTimedActionInstant() and not p:getSafety():isToggleAllowed())
            local h=getHairStylesInstance()
            assert(h:FindMaleStyle("CrewCut"):getName()=="CrewCut")
            assert(getBeardStylesInstance():FindStyle("Chops"):getName()=="Chops")
            p:resetModelNextFrame()
            return dir:ordinal()
        end)
        check("character",function()
            local view={char=p}
            ISCharacterScreen.loadBeardAndHairStyle(view)
            assert(type(view.hairStyle)=="string")
            return view.hairStyle
        end)
        if not ARMOR_CONTROL then
            for _,key in ipairs({"Wolf_Jacket","Wolf_Plate_Carrier","Wolf_Helmet","NV_GPNVG_18"}) do
                check(key,function() return equip(p,key):getID() end)
            end
            check("cell",function()
                local cell=p:getInventory():AddItem("Base.Battery")
                local unit=gear.NV_GPNVG_18
                local action=APOpticsCell:new(p,unit:getID(),cell:getID(),"insert")
                assert(action:complete())
                return APOptics.charge(unit)
            end)
        end
    end
    if not started then return end
    frames=frames+1
    if frames==1 or frames%120==0 then check("status",function() status(p) return frames end) end
    if frames==120 or frames==240 or frames==420 or frames==600 then
        check("clock",function()
            return tostring(getGameTime():getTimeOfDay()).." daylight="..tostring(getClimateManager():getDayLightStrength())
        end)
    end
    -- Isolate the renderer from the mod's daylight gate for the first capture.
    if not ARMOR_CONTROL and (frames==60 or frames==150) then
        check("renderer",function()
            p:setWearingNightVisionGoggles(frames==60)
            assert(p:isWearingNightVisionGoggles()==(frames==60))
            return p:isWearingNightVisionGoggles()
        end)
    end
    if frames==720 then
        check("attacker",function()
            local z=assert(createZombie(p:getX()+1.3,p:getY(),0,nil,0,IsoDirections.W))
            z:pathToCharacter(p)
            return z:getOnlineID()
        end)
    end
    if not ARMOR_CONTROL and (frames==300 or frames==540) then
        check("vision",function()
            local unit=gear.NV_GPNVG_18
            APOptics.dispatch(p,frames==300 and "on" or "off",{id=unit:getID()})
            return "running="..tostring(APOptics.running(p,unit)).." flag="..tostring(p:isWearingNightVisionGoggles())
        end)
    end
end)
