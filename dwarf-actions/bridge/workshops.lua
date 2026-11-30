--@ module = true
-- Physical worksite checks; material hauling never qualifies.
local M={}
local function inside(b,pos,margin)
    return b and pos.z==b.z and pos.x>=b.x1-margin and pos.x<=b.x2+margin
        and pos.y>=b.y1-margin and pos.y<=b.y2+margin
end
function M.get_site(job,pos)
    if not job or not pos then return end
    local class=df.job_type_class[df.job_type.attrs[job.job_type].type]
    if class~='Manufacture' and job.job_type~=df.job_type.CustomReaction then return end
    local b=dfhack.job.getHolder(job)
    if not b or not (df.building_workshopst:is_instance(b) or df.building_furnacest:is_instance(b)) then return end
    if not inside(b,pos,0) then return end
    return b
end
function M.get_construction_site(job,pos)
    if not job or not pos or job.job_type~=df.job_type.ConstructBuilding then return end
    local b=dfhack.job.getHolder(job)
    if inside(b,pos,1) then return b end
end
function M.get_demolition_site(job,pos)
    if not job or not pos or (job.job_type~=df.job_type.DestroyBuilding and job.job_type~=df.job_type.RemoveConstruction) then return end
    local b=dfhack.job.getHolder(job)
    if b then if inside(b,pos,1) then return b end;return end
    -- Finished walls/floors are map constructions and can have no building.
    local p=job.pos
    if p and p.x>=0 and p.y>=0 and p.z==pos.z and math.abs(p.x-pos.x)<=1 and math.abs(p.y-pos.y)<=1 then
        return {id=-job.id-1}
    end
end
get_site=M.get_site
get_construction_site=M.get_construction_site
get_demolition_site=M.get_demolition_site
return M
