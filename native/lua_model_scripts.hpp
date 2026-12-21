#pragma once
namespace pzre {
// A per-state catalog of declared mod models. Parse on first use. These are
// mutable script objects, independent of which meshes the native renderer draws.
inline constexpr char modelScriptApi[] = R"lua(
local sources = ...
local cache = {}
local vector = {}
vector.__index = vector
function vector:set(x,y,z)
    if type(x)=="table" then x,y,z=x.x,x.y,x.z end
    self.x,self.y,self.z=tonumber(x) or 0,tonumber(y) or 0,tonumber(z) or 0
    return self
end
local function vec(value)
    return setmetatable({},vector):set((value or ""):match("^%s*(%S+)%s+(%S+)%s+(%S+)"))
end
local function fields(body)
    local t = {}
    for key,value in body:gmatch("([%w_]+)%s*=%s*([^,{}]+)") do
        t[key:lower()]=value:match('^%s*"?(.-)"?%s*$')
    end
    return t
end
local attachment = {__metatable="ModelAttachment"}
attachment.__index=attachment
local function newAttachment(id,params)
    return setmetatable({id=id,offset=vec(params.offset),rotate=vec(params.rotate),
        scale=tonumber(params.scale) or 1,bone=params.bone},attachment)
end
rawset(_G,"ModelAttachment",{new=function(id) return newAttachment(id,{}) end})
function attachment:getId() return self.id end
function attachment:getOffset() return self.offset end
function attachment:getRotate() return self.rotate end
function attachment:getScale() return self.scale end
function attachment:setScale(value) self.scale=value end
function attachment:getBone() return self.bone end
function attachment:setBone(value) self.bone=value end
local model = {__metatable="ModelScript"}
model.__index=model
function model:getName() return self.name end
function model:getScriptObjectFullType() return self.fullType end
function model:getMeshName() return self.mesh end
function model:getTextureName() return self.texture end
function model:getShaderName() return self.shader end
function model:getScale() return self.scale end
function model:setScale(value) self.scale=value end
function model:isStatic() return self.static end
function model:getAttachmentCount() return #self.list end
function model:getAttachment(i) return self.list[i+1] end
function model:getAttachmentById(id) return self.byId[id] end
function model:addAttachment(a)
    self.list[#self.list+1]=a
    self.byId[a:getId()]=a
    return a
end
function model:removeAttachment(a)
    if type(a)=="number" then a=self:getAttachment(a) end
    for i,v in ipairs(self.list) do
        if v==a then
            self.byId[a:getId()]=nil
            table.remove(self.list,i)
            return a
        end
    end
end
return function(id)
    if not id:find(".",1,true) then id="Base."..id end
    if cache[id] then return cache[id] end
    local body=sources[id]
    if not body then return nil end
    local pattern="attachment%s+([^%s{}]+)%s*(%b{})"
    local params=fields((body:gsub(pattern," ")))
    local script=setmetatable({name=id:match("^[^.]+%.(.+)$"),fullType=id,mesh=params.mesh,
        texture=params.texture,shader=params.shader,scale=tonumber(params.scale) or 1,
        static=(params.static or ""):lower()=="true",list={},byId={}},model)
    for key,block in body:gmatch(pattern) do
        script:addAttachment(newAttachment(key,fields(block)))
    end
    cache[id]=script
    sources[id]=nil
    return script
end
)lua";
} // namespace pzre
