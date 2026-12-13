-- Isolated VisibleItemStorage boot, without a Viewpoint renderer.
local ticks=0
Events.OnTick.Add(function()
    ticks=ticks+1
    if ticks~=3 then return end
    local ok,detail=pcall(function()
        local rows=assert(VIS_ModTrunks,"missing mod trunk definitions")
        local count=0
        for name,box in pairs(rows) do
            assert(box.mod and box.x1<box.x2 and box.z1<box.z2 and box.h>0,name)
            count=count+1
        end
        assert(count>0)
        return count.." mod truck cargo bounds"
    end)
    print("PZRE-COVERAGE storage "..(ok and "ok " or "fail ")..tostring(detail))
end)
