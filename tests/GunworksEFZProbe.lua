-- Disposable solo world only. Invoke the installed mods' own functions.
local function check(label,fn)
    local ok,value=pcall(fn)
    print("PZRE-EFZ "..label.." "..(ok and "ok " or "fail ")..tostring(value))
end
local done=false
local function checkFirearms()
    local p=getPlayer()
    if done or not p then return end
    done=true
    local full="EscapeFromZomboidFirearms.M4A1"
    local gun
    local inventoryGun
    check("script",function()
        local script=assert(getScriptManager():FindItem(full),"no script")
        assert(script:isRanged() and script:getMaxAmmo()==30, "M4A1 definition")
        assert(script:getAmmoType():getItemKey()=="Base.556Bullets","M4A1 round")
        return tostring(script:getAmmoType():getItemKey())
    end)
    check("item",function()
        gun=assert(instanceItem(full),"no item")
        assert(gun:getFullType()==full,gun:getFullType())
        assert(instanceof(gun,"HandWeapon"),"wrong class")
        return gun:getFullType()
    end)
    check("key",function()
        local runtime=require("TW/Runtime")
        return assert(runtime.key(gun), "no EFZ key")
    end)
    check("ammo",function()
        local ammo=require("WeaponSystems/Utils/Ammo")
        local family=assert(ammo.GetFamilyForItem(gun),"no family")
        return family
    end)
    check("magazines",function()
        local mag=require("WeaponSystems/Utils/Magazine")
        local mags=assert(mag.GetMagazineTypesForGun(gun))
        assert(#mags>0,"empty")
        return #mags
    end)
    check("registration",function()
        local d=require("TW/Data")
        local a=require("WeaponSystems/Utils/Ammo")
        local total,found,registered=0,0,0
        for _,entry in pairs(d.weapons) do
            total=total+1
            local script = getScriptManager():FindItem(entry.pz)
            if script and script:getAmmoType() and script:getAmmoType():getItemKey()==entry.ammo then found=found+1 end
            if a.ItemAmmoFamily[entry.pz] then registered=registered+1 end
        end
        local detail=found.." scripts, "..registered.." registered of "..total
        assert(total>0 and found==total and registered==total,detail)
        return detail
    end)
    check("rounds",function()
        local n = 0
        for item,enum in pairs(TWAmmoTypes) do
            assert(AmmoType.get(ResourceLocation.of(tostring(enum)))==enum, item)
            assert(enum:getItemKey()==item and TWAmmoEnumFor(item)==enum, item)
            n = n+1
        end
        assert(n>0, "no custom rounds")
        return n
    end)
    check("parts",function()
        local previous=gun:getWeaponPart("Clip")
        local original=gun:getAllWeaponParts():size()
        if previous then gun:detachWeaponPart(previous) end
        local before=gun:getAllWeaponParts():size()
        local part = assert(instanceItem(gun:getMagazineType()),"missing magazine")
        assert(instanceof(part,"WeaponPart") and part:getPartType()=="Clip", "wrong part")
        assert(part:getMountOn():contains(full),"no M4A1 mount")
        gun:attachWeaponPart(part,true)
        assert(gun:getWeaponPart("Clip")==part, "attached object mismatch "..tostring(gun:getWeaponPart("Clip")))
        assert(gun:getAllWeaponParts():size()==before+1, "attached count "..gun:getAllWeaponParts():size())
        gun:detachWeaponPart(p,part,false)
        assert(gun:getWeaponPart("Clip")==nil and gun:getAllWeaponParts():size()==before, "detach")
        if previous then gun:attachWeaponPart(previous) end
        assert(gun:getAllWeaponParts():size()==original, "restore")
        return part:getFullType()
    end)
    check("inventory",function()
        local inv = p:getInventory()
        local data = ModData.getOrCreate("PZRE.WeaponProbe")
        local live
        if data.expected then
            local items = inv:getItems()
            for i=0,items:size()-1 do
                local it = items:get(i)
                if it:getFullType()==full and it:getModData().pzreProbe then
                    assert(not live, "duplicate M4A1")
                    live=it
                end
            end
            assert(live, "missing saved M4A1")
        else
            live=assert(inv:AddItem(full), "AddItem")
        end
        assert(instanceof(live,"HandWeapon") and live:getFullType()==full, "live type")
        assert(live:getModData().TW and live:getModData().TW.ready,"no live EFZ assembly")
        assert(require("TW/Runtime").key(live)==require("TW/Runtime").key(gun), "live EFZ key")
        local ammo = require("WeaponSystems/Utils/Ammo")
        assert(ammo.GetFamilyForItem(live)==ammo.GetFamilyForItem(gun), "live family")
        local state = data.expected and "restored" or "created"
        local key = data.expected or assert(AmmoType.get(ResourceLocation.of(
            "escapefromzomboidfirearms:bullets_556_ap")),"no 5.56 AP"):getItemKey()
        local round = assert(TWAmmoTypes[key],"custom enum")
        if not data.expected then
            assert(live:getAmmoType()==AmmoType.BULLETS_556, "default ammo")
            live:setAmmoType(round)
            live:setCurrentAmmoCount(7)
            local rounds={}
            for i=1,7 do rounds[i]=key end
            live:getModData().AmmoList=rounds
            local part=assert(live:getWeaponPart("Clip"),"unassembled live magazine")
            part:getModData().pzreSlot="primary"
            live:getModData().pzreProbe=true
            data.partCount=live:getAllWeaponParts():size()
            data.expected=key
        end
        assert(live:getAmmoType()==round and live:getCurrentAmmoCount()==7,"per-item ammo")
        assert(live:getModData().AmmoList[7]==key, "Gunworks round list")
        assert(live:getAllWeaponParts():size()==data.partCount and data.partCount>1, "saved assembly")
        assert(live:getWeaponPart("Clip"):getModData().pzreSlot=="primary", "saved part")
        assert(gun:getAmmoType()==AmmoType.BULLETS_556 and not gun:getWeaponPart("Clip"):getModData().pzreSlot, "cross-item leak")
        inventoryGun=live
        return state.." "..live:getFullType().." "..key
    end)
    check("hands",function()
        local live=assert(inventoryGun, "no inventory gun")
        local javaCheck=getActivatedMods():contains("TimedActionHandsProbe")
        local function expect(expected)
            if javaCheck then
                local got=TimedActionHands.read(p)
                assert(got==expected, "Java hand state "..tostring(got).." expected "..expected)
            end
        end
        assert(p:getCharacterActions():isEmpty(), "another action is active")
        local task={Type="FirearmHandCheck",maxTime=100,isValid=function() return true end}
        local action=LuaTimedActionNew.new(task,p)
        local ok,problem=pcall(function()
            p:StartAction(action)
            assert(p:getCharacterActions():get(0)==action,"action missing")
            expect("no override")
            action:setOverrideHandModelsObject(live,"GunMagazine",true)
            assert(action:getPrimaryHandItem()==live and action:getSecondaryHandMdl()=="GunMagazine")
            assert(not action:getSecondaryHandItem() and not action:getPrimaryHandMdl())
            expect(full.."#"..live:getID().."/GunMagazine")
            action:setOverrideHandModelsString(nil,"GunMagazine",true)
            assert(not action:getPrimaryHandItem() and action:getSecondaryHandMdl()=="GunMagazine")
            expect("-/GunMagazine")
            action:setOverrideHandModelsObject(nil,nil,true)
            assert(not action:getSecondaryHandMdl())
            expect("-/-")
        end)
        if p:getCharacterActions():contains(action) then p:StopAllActionQueue() end
        assert(ok,problem)
        assert(p:getCharacterActions():isEmpty(),"action did not clear")
        expect("empty")
        return javaCheck and "Lua and Java" or "Lua"
    end)
    check("variables", function()
        local name = "PzreFirearmTest"
        assert(not p:containsVariable(name))
        p:setVariable(name, "M4A1")
        assert(p:getVariableString(name)=="M4A1", "value")
        local slot=assert(p:getVariable(name), "slot")
        slot:setValue(true)
        assert(p:getVariableBoolean(name) and slot:getValueBool(), "slot value")
        p:clearVariable(name)
        assert(not p:containsVariable(name) and not p:getVariable(name), "clear")
        return "set/read/slot/clear"
    end)
    if ProjectALife and ProjectALife.Js5Mounts then
        check("js5",function()
            local mount=ProjectALife.Js5Mounts
            local n=0
            for _,id in ipairs(mount.parts) do
                local part=instanceItem(id)
                if part and part:getMountOn():contains(mount.gun) then n=n+1 end
            end
            assert(n==#mount.parts and n>0,n.." of "..#mount.parts)
            return n
        end)
    end
    check("stats", function()
        local stats = require("WeaponSystems/Utils/StatsFactory")
        local copy = assert(instanceItem(full))
        local initial = copy:getMinDamage()
        assert(initial>0 and gun:getMaxDamage()>=initial, "script damage missing")
        stats.Multiply("MinDamage",0.75)(copy,gun)
        assert(copy:getMinDamage()==initial*0.75 and gun:getMinDamage()==initial,"damage leaked")
        stats.RestoreStats(copy,gun,require("WeaponSystems/Utils/Ammo").RestoreStats)
        assert(copy:getMinDamage()==initial,"restore")
        stats.ReapplyAllModifiers(copy)
        local round = assert(AmmoType.get(ResourceLocation.of("escapefromzomboidfirearms:bullets_556_ap")))
        local before=copy:getConditionLowerChance()
        assert(before and before>0,"missing condition denominator")
        require("WeaponSystems/Utils/Ammo").AmmoAdjustWeaponStats(copy,round:getItemKey(),round)
        assert(copy:getMinDamage()==initial*0.75 and copy:getConditionLowerChance()==math.floor(before*0.639),
            "unexpected AP stats "..tostring(copy:getMinDamage()).." "..tostring(copy:getConditionLowerChance()))
        return initial.." base, "..copy:getMinDamage().." AP, "..copy:getMaxRange().." range"
    end)
    check("assembly", function()
        local runtime = require("TW/Runtime")
        local copy = assert(instanceItem(full))
        local tree,_,_,problem = runtime.read(copy)
        assert(not problem and next(tree),tostring(problem or "empty build"))
        assert(copy:getModData().TW.ready, "EFZ marks assembly incomplete")
        assert(copy:getWeaponPart("Clip"),"no magazine")
        return copy:getAllWeaponParts():size().." parts"
    end)
    check("model",function()
        local render=require("TW/Render")
        local script=assert(getScriptManager():getModelScript(gun:getWeaponSprite()),"missing script")
        assert(script:getMeshName() and script:getTextureName() and render.configured>0,"no configured model")
        assert(script:getAttachmentById("muzzle") and script:getAttachmentById("world"),"no anchors")
        assert(script:getAttachmentCount()>3 and script==ScriptManager.instance:getModelScript(gun:getWeaponSprite()),
            "unconfigured or missing shared script")
        return script:getMeshName().." anchors="..script:getAttachmentCount()
    end)
    if not TWZB then
        check("notice",function()
            local report=assert(FadedJavaLoaderBridge.getMissingPatchTarget,"missing provider diagnostic")
            assert(not report("TimedActionHandsProbe"),"failure leaked across mods")
            local target=report("EscapeFromZomboidFirearms")
            if not target then return "no missing game method reported" end
            assert(TWJavaNotice.state()=="blocked","EFZ warning state changed")
            local text=TWJavaNotice.text("blocked")
            local method=assert(target:match("([%w_$]+#[%w_$]+)$") or target:match("%.([%w_$]+)$")):gsub("#",".")
            assert(text:find(method,1,true),"missing patch detail")
            assert(text:find(getText("UI_TW_JavaLost"),1,true),"missing feature list")
            assert(not text:find("mod_approvals.json",1,true),"wrong approval advice")
            return target
        end)
    end
    check("java",function()
        assert(type(TWZB)=="table","TWZB missing")
        local version=TWZB.version()
        local expected=assert(TWVersionManifest and TWVersionManifest.javaVersion,"no version manifest")
        assert(type(version)=="string" and version~="" and version==expected,"Java and Lua version mismatch")
        local gate=assert(TWDeviceGate,"no Java export")
        local drawn=gate.weaponDrawn(p)
        assert(type(drawn)=="boolean","weaponDrawn did not return a boolean")
        return "version="..version.." weaponDrawn="..tostring(drawn)
    end)
end
Events.OnTick.Add(checkFirearms)
