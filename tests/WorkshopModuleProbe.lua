-- Require the installed modules explicitly. Some are data-only tables and
-- cannot produce any outgoing call evidence even when required successfully.
local done=false
local modules={}
local function check(name,body)
    local ok,detail=pcall(body)
    print("PZRE-COVERAGE "..name.." "..(ok and "ok " or "fail ")..tostring(detail))
end
local function inspect(name,member)
    check("module "..name,function()
        local m=require(name)
        assert(type(m)=="table" and rawequal(m,require(name)),"missing or uncached table")
        local kind=type(m[member])
        if member=="HorseAccessory" then
            assert(m[member]~=nil and getScriptManager():getItemsTag(m[member]):size()>0)
        elseif member=="Gather" or member=="validActions" then
            assert(kind=="table")
        elseif member=="TROT" then
            assert(kind=="string")
        else
            assert(kind=="function","missing function "..member)
        end
        modules[name]=m
        return member.." "..type(m[member])
    end)
end

Events.OnTick.Add(function()
    local p=getPlayer()
    if done or not p then return end
    done=true
    inspect("HorseMod/Mounting","canDismountUrgent")
    inspect("HorseMod/mount/MountController","new")
    inspect("HorseMod/Stamina","get")
    inspect("HorseMod/sound/HorseSoundFootsteps","getSoundForGait")
    inspect("HorseMod/definitions/AnimationVariable","TROT")
    inspect("HorseMod/HorseRegistries","HorseAccessory")
    inspect("HorseMod/patches/ActionBlocker","validActions")
    inspect("Kalyndra/HealingAimPreview","clearPath")
    inspect("Kalyndra/KV_CampaignPostSound","pulse")
    inspect("Kalyndra/MageTipFrames","Gather")
    inspect("Kalyndra/MasterKeyAim","cursorMoved")
    inspect("Kalyndra/NecromancyAimPreview","available")
    inspect("Kalyndra/PushAimPreview","segments")
    inspect("Kalyndra/SentryAura","pulse")
    inspect("Kalyndra/VortexAimPreview","sample")
    inspect("Kalyndra/CampaignFixtureOccupancy","canPlace")
    inspect("Kalyndra/CampaignSiegeTerrain","isPortalSealed")
    inspect("Kalyndra/ForestryTerrain","isNatural")
    inspect("Kalyndra/MasterKeyVehicle","target")
    check("horse controller",function()
        local mounting=modules["HorseMod/Mounting"]
        assert(mounting.canDismountUrgent(p))
        local vars=modules["HorseMod/definitions/AnimationVariable"]
        local flags,data={}, {horsemod={stamina={}}}
        local mount={
            getVariableBoolean=function(_,key) return flags[key] or false end,
            getVariableFloat=function(_,key,default) return default end,
            getModData=function() return data end,
        }
        local stamina=modules["HorseMod/Stamina"]
        stamina.STAMINA_MOD_DATA.initialiser(mount,data.horsemod.stamina)
        assert(stamina.get(mount)==100 and stamina.modify(mount,-5,false)==95)
        local pair={rider=p,mount=mount,getAnimationVariableBoolean=mount.getVariableBoolean,
            setAnimationVariable=function(_,key,v) flags[key]=v end}
        local controller=modules["HorseMod/mount/MountController"].new({pair=pair})
        assert(controller:getDirection()==p:getDir() and controller:getCurrentSpeed()==0)
        assert(controller:getMovementState()=="idle" and not controller:canJump())
        controller.movement:setCurrentSpeed(7)
        assert(controller:getMovementState()=="walking")
        controller:toggleTrot()
        assert(controller:getMovementState()=="trot" and not controller:canJump())
        pair:setAnimationVariable(vars.GALLOP,true)
        assert(controller:getMovementState()=="gallop" and controller:canJump())
        controller:jump()
        assert(controller.queuedJump)
        controller.movement:beginJumpCooldown()
        assert(not controller:canJump())
        local feet=modules["HorseMod/sound/HorseSoundFootsteps"]
        assert(feet.getSoundForGait("idle",nil)==nil and feet.byGait.gallop.smooth)
        assert(modules["HorseMod/patches/ActionBlocker"].validActions.HorseMod_HorseJump)
        return "fixture mount, installed controller, stamina, gaits, jump queue and cooldown"
    end)
    check("kalyndra helpers",function()
        local aim=modules["Kalyndra/MasterKeyAim"]
        assert(not aim.cursorMoved(5,6,{x=5,y=6}) and aim.cursorMoved(5,6,{x=6,y=6}))
        local aura=modules["Kalyndra/SentryAura"]
        local beat,factor=aura.pulse(aura.phase(0,0,0))
        assert(beat==0 and factor==1)
        assert(#modules["Kalyndra/MageTipFrames"].Gather.standing>1)
        assert(modules["Kalyndra/HealingAimPreview"].spells.deep_heal)
        assert(not modules["Kalyndra/ForestryTerrain"].isNatural(nil))
        assert(not modules["Kalyndra/CampaignSiegeTerrain"].isPortalSealed())
        return "cursor movement, aura timing, frame data and terrain predicates"
    end)
end)
