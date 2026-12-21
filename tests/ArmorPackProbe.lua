-- Exercise the installed mod directly in an isolated, fresh harness world.
local done, frames, opened = false, 0, nil
local function check(name, fn)
    local ok, result = pcall(fn)
    print("PZRE-ARMOR "..(ok and "ok " or "fail ")..name.." "..tostring(result))
end
Events.OnTick.Add(function()
    local p = getPlayer()
    if done then
        frames=frames+1
        if frames==60 and opened then
            check("layout",function()
                assert(APRoom.windows[p:getPlayerNum()]==opened,"room closed")
                assert(opened.nodes and #opened.nodes>0 and #opened.hits>0,"no controls")
                return #opened.hits
            end)
        end
        return
    end
    -- The harness initializes a temporary world before save_world. Do not
    -- seed inventory until the target character reaches the scripted warp.
    if not p or math.abs(p:getX()-8150.5)>2 or math.abs(p:getY()-11738.5)>2 then return end
    done = true
    local prefix = "Base.APK_"
    check("catalog", function()
        for _, key in ipairs({"Wolf_Jacket","Wolf_Helmet","Wolf_Plate_Carrier","Bag_ZIP","NV_GPNVG_18"}) do
            local item = instanceItem(prefix..key)
            assert(item and item:getFullType()==prefix..key,key)
            assert(APRoom.wearable(item),key.." slot="..tostring((APRoom.slot(item))))
        end
        return "5 wearables"
    end)
    check("inventory", function()
        local scripts = getScriptManager():getAllItems()
        local total, failed, first = 0, 0, ""
        for i=0,scripts:size()-1 do
            local script=scripts:get(i)
            local name=script:getFullName()
            if name:sub(1,#prefix)==prefix then
                total=total+1
                local it=instanceItem(name)
                if not it or it:getFullType()~=name or
                    (script:getClothingItem() and not it:getClothingItem()) then
                    if failed==0 then first=name end
                    failed=failed+1
                end
            end
        end
        assert(total>0 and failed==0,failed.."/"..total.." missing, first "..first)
        return total
    end)
    check("optics", function()
        local spec = APOptics.spec(instanceItem(prefix.."NV_GPNVG_18"))
        assert(spec and spec.up==prefix.."NV_GPNVG_18_OFF" and spec.model=="GPNVG-18")
        assert(APOptics.spec(instanceItem(spec.up))==spec)
        local goggles=instanceItem(spec.down)
        APOptics.position(p,goggles,false)
        assert(goggles:getVisual():getItemType()==spec.up,"raise")
        APOptics.position(p,goggles,true)
        assert(goggles:getVisual():getItemType()==spec.down,"lower")
        return spec.model
    end)
    local jacket
    local state = ModData.getOrCreate("PZRE.ArmorQA")
    local reopening = state.saved
    check(reopening and "restored" or "created", function()
        local inv = p:getInventory()
        if state.saved then
            local items = inv:getItems()
            for i=0,items:size()-1 do
                local it=items:get(i)
                if it:getFullType()==prefix.."Wolf_Jacket" then jacket=it end
            end
        else
            jacket=inv:AddItem(prefix.."Wolf_Jacket")
            jacket:getModData().aprLevel=1
            state.saved=true
        end
        assert(jacket,"missing jacket")
        assert(APRoom.level(jacket)==1,"upgrade lost")
        return jacket:getFullType()
    end)
    check("defense",function()
        assert(jacket)
        APRoom.apply(p,jacket)
        APRoom.apply(p,jacket)
        local data=jacket:getModData()
        assert(data.aprBase and data.aprBase.bite==16 and data.aprBase.scratch==31,"base")
        assert(jacket:getBiteDefense()==18 and jacket:getScratchDefense()==34 and jacket:getBulletDefense()==0,"bonuses")
        return "18/34/0"
    end)
    check("wear",function()
        assert(jacket)
        if not reopening then p:setWornItem(APRoom.slot(jacket),jacket) end
        assert(p:getWornItems():contains(jacket),"jacket not worn")
        assert(p:getWornItem(APRoom.slot(jacket))==jacket,"wrong jacket slot")
        return APRoom.slot(jacket)
    end)
    check("snapshot",function()
        local snap=APRoom.snapshot(p)
        assert(jacket and snap.byId[jacket:getID()]==jacket,"missing gear")
        return #snap.gear
    end)
    check("measure",function()
        local stats=APRoom.measure(jacket)
        assert(stats.covered==8,"expected 8 covered parts, got "..tostring(stats.covered))
        assert(math.abs(stats.insulation-0.341)<0.001 and math.abs(stats.wind-0.95)<0.001 and math.abs(stats.water-0.7)<0.001,"climate")
        assert(stats.bite>0 and stats.scratch>0,"defense")
        return stats.covered
    end)
    check("power",function()
        local inv=p:getInventory()
        local device=APOptics.worn(p)
        if not reopening then
            local helmet=inv:AddItem(prefix.."Wolf_Helmet")
            p:setWornItem(APRoom.slot(helmet),helmet)
            assert(p:getWornItems():contains(helmet),"helmet not worn")
            device=inv:AddItem(prefix.."NV_GPNVG_18")
            assert(APFit.canWear(p,device),"missing helmet support")
            local cell=inv:AddItem("Base.Battery")
            cell:setCurrentUses(math.floor(0.75*cell:getMaxUses()))
            state.charge=APOptics.cellLevel(cell)
            local action=APOpticsCell:new(p,device:getID(),cell:getID(),"insert")
            assert(action:isValid() and action:complete(),"battery insertion")
            assert(not inv:containsRecursive(cell),"battery duplicated")
            p:setWornItem(APRoom.slot(device),device)
        end
        assert(device and APOptics.worn(p)==device,"goggles not worn")
        assert(APOptics.charge(device)>0 and math.abs(APOptics.charge(device)-state.charge)<0.001,"lost charge")
        if reopening then assert(APOptics.gain(device)==70,"gain not saved") end
        local args={id=device:getID(),value=70}
        APOptics.dispatch(p,"on",args)
        assert(APOptics.running(p,device),"power on")
        APOptics.dispatch(p,"gain",args)
        assert(APOptics.gain(device)==70,"gain")
        APOptics.dispatch(p,"off",args)
        assert(not APOptics.running(p,device),"power off")
        local charge=APOptics.charge(device)
        if reopening then
            local eject=APOpticsCell:new(p,device:getID(),0,"eject")
            assert(eject:isValid() and eject:complete() and APOptics.charge(device)==nil,"battery ejection")
            local list=inv:getItems()
            local recovered=0
            for i=0,list:size()-1 do
                local item=list:get(i)
                if item:getFullType()=="Base.Battery" then
                    recovered=recovered+1
                    assert(math.abs(APOptics.cellLevel(item)-charge)<0.001,"battery charge changed")
                end
            end
            assert(recovered==1,"expected a single recovered battery")
        end
        return charge
    end)
    check("room",function()
        assert(jacket)
        APRoom.open(p,jacket)
        opened=assert(APRoom.windows[p:getPlayerNum()])
        assert(opened.selected==jacket,"wrong selection")
        return "opened"
    end)
end)
