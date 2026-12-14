-- Disposable solo worlds only. Exercise the installed mod's own entry points.
-- The game harness parks a CarNormal nearby. Let A-Life spawn the speakers.
local function check(name, fn)
    local ok, value, detail = pcall(fn)
    print("PZRE-INTERACT " .. name .. " " .. (ok and value and "ok" or "fail") .. " " ..
        tostring(ok and detail or value))
end
local function state(t)
    local fields = {}
    for k,v in pairs(t or {}) do
        if type(v) == "number" and v > 0 then fields[#fields+1] = tostring(k) .. "=" .. tostring(v) end
    end
    table.sort(fields)
    return table.concat(fields, " ")
end
local function testVehicle(a, car)
    local saved=car:getModData().WorkshopDriveProbe
    check("arrival", function()
        local site,arrival,seats
        local tries=0
        for j=-18,18,2 do
            for i=-18,18,2 do
                local x,y=8150.5+i,11738.5+j
                if a.Cars9.roadAt(x,y) and not a.Cars9.placementRefusal(x,y,0) and
                   math.abs(x-car:getX())+math.abs(y-car:getY())>7 and i*i+j*j>16 then
                    site={x=x,y=y,route={{x=x+3,y=y}}}
                    tries=tries+1
                    arrival,seats=a.VehicleArrivalVehicle.create(site,951,"Base.CarNormal")
                    if arrival or tries>=6 then break end
                end
            end
            if arrival or tries>=6 then break end
        end
        assert(site,"no paved site near test location")
        assert(arrival,seats)
        assert(arrival~=car and #seats>0 and arrival:getScriptName()=="Base.CarNormal")
        local id=arrival:getId()
        assert(a.VehicleArrivalVehicle.remove(arrival) and arrival:isRemovedFromWorld())
        assert(not car:isRemovedFromWorld())
        if not saved then
            car=assert(a.VehicleArrivalVehicle.create(site,952,"Base.CarNormal"))
        end
        return true,"created and removed id="..id
    end)
    if saved then
        check("restored",function()
            return saved.id==car:getId() and math.abs(car:getX()-saved.x)<0.05 and
                math.abs(car:getY()-saved.y)<0.05,car:getId()
        end)
    end
    local function describePart(id)
        local p = car:getPartById(id)
        return p and string.format("%s=%s,%s,%s,%s",id,tostring(p:getCondition()),
            tostring(p:getContainerContentAmount()),tostring(p:getContainerCapacity()),tostring(p:isInventoryItemUninstalled())) or "-"
    end
    check("prepare", function() return a.CarSpawnCondition.prepare(car) end)
    print("PZRE-INTERACT parts " .. describePart("Engine") .. " " .. describePart("Battery") .. " " .. describePart("GasTank") ..
        " quality=" .. tostring(car:getEngineQuality()) .. " seat=" .. tostring(car:isSeatInstalled(0)))
    check("entrance", function()
        local pt = a.DrivingEntry.point(car, 0)
        return pt and pt.x and pt.y, pt and (pt.x .. "," .. pt.y)
    end)
    check("fit", function()
        local seats = {}
        local err = a.VehicleArrivalVehicle.fit(car, 953, seats)
        return not err and seats[1] == 0, err or #seats
    end)
    return car
end
local npc, vehicle, done, tick, trip, uid = nil, nil, false, 0, nil, nil
Events.OnTick.Add(function()
    local a, player = ProjectALife, getPlayer()
    if not player or not a or not a.Runtime.started then return end
    tick = tick + 1
    if trip then
        check("drive",function()
            local p=vehicle:getPassengerPositionWorldPos(vehicle:getPassengerPosition(0,"inside"),Vector3f.new())
            local facing=vehicle:getForwardVector(Vector3f.new())
            assert(math.abs(vehicle:getX()-trip.target)<0.03 and facing:x()>0.99,"vehicle drifted "..vehicle:getX().." yaw "..facing:x())
            assert(npc:getVehicle()==vehicle and math.abs(npc:getX()-p:x())<0.1 and math.abs(npc:getY()-p:y())<0.1,"passenger drifted "..npc:getX().." expected "..p:x())
            vehicle:getModData().WorkshopDriveProbe={id=vehicle:getId(),x=vehicle:getX(),y=vehicle:getY()}
            return true,vehicle:getId().." at "..vehicle:getX()..","..vehicle:getY()
        end)
        check("exit",function()
            assert(a.DrivingSeats.exit(vehicle,npc) and not vehicle:isSeatOccupied(0) and a.DrivingSeats.vehicle(npc)==nil)
            npc:setX(trip.x)
            npc:setY(trip.y)
            assert(a.Watchdog.acceptMove(uid,npc))
            return true,"left seat"
        end)
        trip=nil
    end
    if tick % 15 ~= 0 or PZREIdleProbePending then return end
    if not vehicle then
        local list = getCell():getVehicles()
        for i=0,list:size()-1 do
            local car = list:get(i)
            if car:hasModData() and car:getModData().WorkshopDriveProbe then
                vehicle = car
                break
            elseif car:getScriptName() == "Base.CarNormal" and math.abs(car:getX()-8158.5) < 2 and math.abs(car:getY()-11738.5) < 2 then
                vehicle = car
            end
        end
        if vehicle then vehicle=testVehicle(a,vehicle) end
    end
    if not npc and vehicle then
        local active = {}
        a.ActorRegistry.each(function(r) active[r.uid] = r end)
        for key, row in pairs(a.Watchdog.bindings) do
            local body = row.shell
            local record = active[key]
            -- This scenario requires a reply. A hostile NPC can hear the
            -- greeting and deliberately refuse it, even when talkable.
            if body and body:isExistInTheWorld() and not body:isDead() and record and
               record.lifecycle == "active" and a.Talk.talkable(body,record) and
               a.Talk.stance(record,player)~="hostile" then
                npc = body
                uid = key
                print("PZRE-INTERACT selected uid=" .. uid)
                break
            end
        end
    end
    if done or not npc or not npc:isExistInTheWorld() or math.floor(player:getX()) ~= 8150 then return end
    done = true
    local x, y = player:getX(),player:getY()
    local tile = getCell():getGridSquare(math.floor(x)+1, math.floor(y), 0)
    if not tile or not tile:isFree(false) then tile = player:getSquare() end
    npc:getPathFindBehavior2():cancel()
    npc:setX(tile:getX()+0.55)
    npc:setY(tile:getY()+0.55)
    npc:setZ(0)
    assert(a.Watchdog.acceptMove(uid,npc))
    npc:faceThisObject(player)
    print(string.format("PZRE-INTERACT near %.2f %.2f player %.2f %.2f listeners=%d",
        npc:getX(),npc:getY(),player:getX(),player:getY(),#a.Talk.listeners(player,12)))
    check("visibility", function() return npc:CanSee(player) == true end)
    check("projection", function()
        local x,y,z=player:getX(),player:getY(),player:getZ()
        local sx,sy=isoToScreenX(0,x,y,z),isoToScreenY(0,x,y,z)
        local dx=isoToScreenX(0,x+1,y,z)-sx
        local dy=isoToScreenY(0,x+1,y,z)-sy
        local head=isoToScreenY(0,x,y,z+0.7)
        return sx>0 and sx<getPlayerScreenWidth(0) and sy>0 and sy<getPlayerScreenHeight(0)
            and dx>0 and dy>0 and head<sy and isoToScreenX(0,x,y+1,z)<sx,
            string.format("feet=%.1f,%.1f tile=%.1f,%.1f head=%.1f",sx,sy,dx,dy,head)
    end)
    check("conversation", function()
        local message=vehicle:getModData().WorkshopDriveProbe and "How are you?" or "Hello"
        local delivered=a.TalkInput.say(message,false)
        check("player-speech",function()
            return player:isSpeaking() and player:getSayLine()==message,player:getSayLine()
        end)
        return delivered
    end)
    check("boundary", function() return a.LineOfFire.hasClearBoundary(npc,player,"melee") end)
    check("strike", function()
        local victim = assert(createZombie(npc:getX()+0.2,npc:getY(),0,nil,0,IsoDirections.S))
        local tool = assert(instanceItem("Base.Hammer"))
        local before = victim:getHealth()
        local hit = a.Combat.strikeZombie(npc,victim,tool,"HeadLeft",1)
        local after = victim:getHealth()
        if not victim:isDead() then victim:removeFromWorld() end
        return hit and after < before, tostring(before) .. " -> " .. tostring(after)
    end)
    check("board", function()
        local car = assert(vehicle)
        local seats = a.DrivingSeats
        local x,y = npc:getX(),npc:getY()
        assert(seats.enter(car,0,npc), "entry refused")
        assert(a.Watchdog.acceptMove(uid,npc))
        assert(seats.vehicle(npc)==car and car:getSeat(npc)==0 and car:isDriver(npc) and car:getCharacter(0)==npc)
        assert(car:isSeatOccupied(0) and math.abs(npc:getX()-car:getX())<3 and math.abs(npc:getY()-car:getY())<3)
        assert(not car:permanentlyRemove())
        trip={x=x,y=y,target=car:getX()+0.25}
        return true,"entered and seated"
    end)
    check("route",function()
        assert(a.DrivingScripted.place(vehicle,trip.target,vehicle:getY(),0))
        return math.abs(vehicle:getX()-trip.target)<0.03,"scripted step "..vehicle:getX().." expected "..trip.target
    end)
end)
Events.OnSave.Add(function()
    local a = ProjectALife
    print("PZRE-INTERACT talk " .. state(a.Talk.metrics))
    print("PZRE-INTERACT speech " .. state(a.Speech.metrics))
    print("PZRE-INTERACT bubbles " .. state(a.SpeechBubbles and a.SpeechBubbles.metrics))
    print("PZRE-INTERACT combat " .. state(a.Combat.metrics))
end)
