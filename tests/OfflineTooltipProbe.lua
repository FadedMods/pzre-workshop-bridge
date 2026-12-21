-- English-only test mod. Uses the normal mod draw list, with no translation keys.
Events.OnPostUIDraw.Add(function()
    local list = pzre.drawList
    local function box(x,y,w,h,r,g,b)
        list[#list+1] = {k="rect",x=x,y=y,w=w,h=h,r=r,g=g,b=b,a=0.97}
    end
    local function line(text,y,r,g,b)
        list[#list+1] = {k="text",text=text,x=782,y=y,r=r,g=g,b=b,a=1,align="left"}
    end
    box(758,144,650,140,0.48,0.48,0.48)
    box(759,145,648,138,0.08,0.09,0.12)
    line("Air filter",162,1,0.86,0.52)
    line("This filter removes dust from the air.",194,1,1,1)
    line("Replace the filter before entering the building.",220,1,1,1)
    line("Repair cost: 12 bolts",250,0.68,0.88,0.68)
end)
