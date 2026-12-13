-- Disposable fixture only. These tests require the installed Horse and KalyndraVale mods.
local done=false
local function check(name, body)
    local ok,result=pcall(body)
    print("PZRE-COVERAGE "..name.." "..(ok and "ok " or "fail ")..tostring(result))
end

Events.OnTick.Add(function()
    local p=getPlayer()
    if done or not p then return end
    done=true
    check("custom perks",function()
        local skill=assert(Perks.Destruction)
        assert(skill:getParent()==Perks.Magick and Perks.KalyndraArcaneMagic)
        assert(Perks.FromString("Destruction")==skill and Perks.fromIndex(skill:index())==skill)
        assert(PerkFactory.PerkList:contains(skill) and Perks.fromIndex(Perks.getMaxIndex())==Perks.MAX)
        assert(skill:getXpForLevel(1)==75 and skill:getTotalXpForLevel(2)==225)
        local xp=p:getXp()
        local base=xp:getXP(Perks.Strength)
        assert(p:getPerkLevel(skill)==0)
        xp:AddXPNoMultiplier(skill,74)
        assert(xp:getXP(skill)==74 and p:getPerkLevel(skill)==0)
        xp:AddXPNoMultiplier(skill,151)
        assert(p:getPerkLevel(skill)==2 and p:getPerkLevel(Perks.Magick)==0)
        xp:AddXPNoMultiplier(skill,-225)
        assert(xp:getXP(skill)==0 and xp:getXP(Perks.Strength)==base)
        return PerkFactory.PerkList:size().." registered perks, two custom level thresholds"
    end)
    check("mod parameters",function()
        local manager=getScriptManager()
        local script=assert(manager:FindItem("Base.Hammer"))
        script:DoParam("WorkshopTestLabel = Fixture")
        script:DoParam("WorkshopTestNumber", "12.5")
        local first,second=instanceItem(script),instanceItem(script)
        assert(first:getModData().WorkshopTestNumber==12.5)
        first:getModData().WorkshopTestLabel="modified"
        assert(second:getModData().WorkshopTestLabel=="Fixture")
        local all=manager:getAllItems()
        local jewelry,custom=0,0
        for i=0,all:size()-1 do
            local current=all:get(i)
            if current:getCanHaveHoles()==false then
                local item=instanceItem(current)
                local slots=item:getBloodClothingType()
                assert(item:getCanHaveHoles()==false and slots:size()==6 and slots:contains(BloodClothingType.Neck))
                jewelry=jewelry+1
            end
            if current:getFullName():find("Katana") and instanceItem(current):getModData().isSword=="true" then
                custom=custom+1
            end
        end
        assert(jewelry>0,"no modified accessories")
        assert(custom>0,"missing custom item metadata")
        return jewelry.." accessories, "..custom.." Katana names with custom metadata"
    end)
    check("mod actions",function()
        local item=assert(p:getInventory():AddItem("Base.Hammer"))
        assert(item:getModData().WorkshopTestLabel=="Fixture","live item defaults")
        local action=Kalyndra.PotionAction:new(p,item,false)
        local ok,reason=action:isValid()
        assert(p:getInventory():containsRecursive(item) and p:getInventory():getItemWithIDRecursiv(item:getID())==item)
        assert(not ok and reason=="wrong_fluid",tostring(reason))
        action:update()
        local equip=require("HorseMod/TimedActions/HorseEquipGear")
        local remove=require("HorseMod/TimedActions/HorseUnequipGear")
        local task={character=p,attachmentDef={},accessory=instanceItem("Base.Hammer")}
        assert(equip.getDuration(task)==120 and remove.getDuration(task)==120)
        task.attachmentDef={equipBehavior={time=74},unequipBehavior={time=21}}
        assert(equip.getDuration(task)==74 and remove.getDuration(task)==21)
        assert(equip.complete(task)==false,"accepted an item outside the player's inventory")
        return "wrong fluid, equipment durations and inventory rejection"
    end)
    check("legacy skills",function()
        local name="PZFateMagicTraitsKeepClean"
        local definition=assert(TraitFactory.getTrait(name))
        assert(definition:getCost()==16 and definition:getType()==name and TraitFactory.getTraits():contains(definition))
        local traits=p:getTraits()
        assert(not p:HasTrait(name) and traits:add(name) and not traits:add(name))
        assert(p:HasTrait(name) and traits:remove(name) and not p:HasTrait(name))
        local known=p:getKnownRecipes()
        if p:getProfessionId()=="burglar" then assert(known:contains("CopyBuildingKey")) end
        assert(p:learnRecipe("FixtureRecipe") and not p:learnRecipe("FixtureRecipe"))
        assert(known:contains("FixtureRecipe") and known:remove("FixtureRecipe"))
        assert(not p:isRecipeActuallyKnown("FixtureRecipe"))
        return known:size().." recipe names, "..TraitFactory.getTraits():size().." legacy traits"
    end)
    check("overlays",function()
        local reg=getContainerOverlays()
        local names=assert(reg:getUnderlyingSpriteNames("trash&junk_01_0"),"no reverse index")
        local mod="trashcontainers_erika_01_59"
        assert(names:contains(mod) and names:contains("trashcontainers_01_17"),"stock/mod overlay")
        assert(reg:hasOverlays({getSprite=function() return {getName=function() return mod end} end}))
        local values=assert(IsoWorld.PropertyValueMap:get("container"))
        assert(values:contains("jewelryBox") and values:contains("tissueBox"))
        assert(IsoWorld.instance==getWorld() and values:size()>2)
        local tiles=getTileOverlays()
        assert(tiles~=reg and tiles:getUnderlyingSpriteNames("storage_01_71"):contains("melos_tiles_furniture_random_01_91"))
        return names:size().." sprites, "..values:size().." container values"
    end)
    check("attachments",function()
        local list=p:getAttachedItems()
        local inv=p:getInventory()
        local belt=assert(inv:AddItem("Base.Belt2"))
        local hammer=assert(inv:AddItem("Base.Hammer"))
        p:setWornItem("Belt",belt)
        local previous=list:size()
        p:setAttachedItem("Belt Left",hammer)
        assert(list:size()==previous+1 and list:contains(hammer))
        local found=false
        for i=0,list:size()-1 do
            local entry=list:get(i)
            if entry:getItem()==hammer then
                assert(entry:getLocation()=="Belt Left" and list:getItemByIndex(i)==hammer)
                assert(p:getAttachedItem(entry:getLocation())==hammer)
                found=true
            end
        end
        p:removeAttachedItem(hammer)
        assert(found and not list:contains(hammer) and list:size()==previous)
        return "native attach, enumerate, detach"
    end)
    check("profession",function()
        local desc=p:getDescriptor()
        local id=assert(desc:getProfession(),"missing native profession")
        local current=assert(desc:getCharacterProfession(),"unknown occupation "..id)
        local selected=assert(KalyndraRegistry.Profession)
        assert(current:getName()==id and desc:isCharacterProfession(current))
        assert(selected==CharacterProfession.get(ResourceLocation.of("kalyndra:vale")))
        assert(selected:getName()=="vale" and selected~=current)
        assert(not desc:isCharacterProfession(nil) and not Kalyndra.Profile.isSelected(desc))
        assert(Kalyndra.Profile.isSelected({isCharacterProfession=function(_,value) return value==selected end}))
        return "native "..id..", custom "..tostring(selected)
    end)
    check("outfit",function()
        local eyes=ItemBodyLocation.get(ResourceLocation.of("base:eyes"))
        assert(eyes:getTranslationName()=="Eyes")
        local outfit=Kalyndra.CreationOutfit.definition()
        assert(outfit.Eyes and #outfit.Eyes.items==2)
        local n=0
        for _ in pairs(outfit) do n=n+1 end
        assert(n>1)
        return n.." configured slots"
    end)
    check("horse definitions",function()
        local horse=require("HorseMod/definitions/HorseDefinitions")
        for _,stage in ipairs({"filly","mare","stallion"}) do
            assert(AnimalDefinitions.animals[stage] and AnimalAvatarDefinition[stage],stage)
            for _,breed in ipairs(horse.SHORT_NAMES) do
                assert(AnimalPartsDefinitions.animals[stage..breed],stage..breed)
            end
        end
        assert(AnimalGenomeDefinitions.genes.stamina.minValue==0.8)
        assert(AnimalDefinitions.genome.horse.genes.stamina=="stamina")
        assert(RanchZoneDefinitions.type.horsesmall and RanchZoneDefinitions.type.horselarge)
        return #horse.SHORT_NAMES.." breeds, 3 stages"
    end)
    check("horse clips",function()
        local viewer=AnimationViewerState.checkInstance()
        local names=viewer:fromLua1("getClipNames","HorseMod.Stallion")
        assert(names:size()>0 and names:contains("Horse_Gallop_Left") and names:contains("Horse_Dead"))
        assert(viewer:fromLua1("getClipNames","Missing.UnknownModel"):isEmpty())
        viewer:fromLua0("exit")
        assert(not pcall(viewer.fromLua1,viewer,"getClipNames","HorseMod.Stallion"))
        return names:size().." named clip assets"
    end)
    check("horse stamina",function()
        local stamina=require("HorseMod/Stamina")
        local types=require("HorseMod/HorseModData")
        assert(stamina==require("HorseMod/Stamina") and types.modDataKinds.stamina==stamina.STAMINA_MOD_DATA)
        local data={horsemod={stamina={}}}
        local body={getModData=function() return data end,getVariableBoolean=function() return false end}
        stamina.STAMINA_MOD_DATA.initialiser(body,data.horsemod.stamina)
        assert(stamina.get(body)==100)
        assert(stamina.modify(body,-75,false)==25 and stamina.runSpeedFactor(body)==0.25)
        assert(stamina.shouldRun(body,{run=true},true))
        assert(stamina.modify(body,-50,false)==0 and not stamina.shouldRun(body,{run=true},true))
        assert(stamina.set(body,150,false)==100)
        return "installed mod logic with fixture body"
    end)
    check("horse loot",function()
        local items=SuburbsDistributions.Bag_BirthdayBasket.items
        local weights={}
        for i=1,#items,2 do weights[items[i]]=items[i+1] end
        assert(weights.JacquesBeaver and weights["HorseMod.CricketHorse"]==weights.JacquesBeaver)
        return "plushie weight "..weights.JacquesBeaver
    end)
    check("horse equipment",function()
        local registry=require("HorseMod/HorseRegistries")
        local items=getScriptManager():getItemsTag(registry.HorseAccessory)
        local bags=0
        for i=0,items:size()-1 do
            local script=items:get(i)
            local item=assert(instanceItem(script))
            assert(item:getFullType()==script:getFullName())
            assert(forageSystem.forageDefinitions[script:getFullName()],script:getFullName())
            if item:getMaxCapacity()>0 then
                assert(item:getMaxCapacity()==script:getCapacity())
                bags=bags+1
            end
        end
        assert(bags>0,"no bags with positive capacity")
        return items:size().." accessories, "..bags.." bags"
    end)
end)
