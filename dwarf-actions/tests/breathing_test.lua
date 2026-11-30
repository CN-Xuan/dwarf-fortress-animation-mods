local root=...
local motion=dofile(root..'/bridge/motion.lua')
local min,max=math.huge,0
local consecutive_rest,longest_rest=0,0
local peak_tick,different_phase
for tick=50,750 do
    local scale=motion.breathing(tick,42,0)
    assert(scale>=0 and scale<=50,'breathing stays within the torso movement limit')
    assert(math.abs(scale-motion.breathing(tick+1,42,0))<=1,'change between ticks is gradual')
    if scale==0 then consecutive_rest=consecutive_rest+1 else consecutive_rest=0 end
    longest_rest=math.max(longest_rest,consecutive_rest)
    if scale==50 then peak_tick=tick end
    if scale~=motion.breathing(tick,43,0) then different_phase=true end
    min,max=math.min(min,scale),math.max(max,scale)
end
assert(min==0 and max==50,'breathing completes a full inhale and exhale')
assert(longest_rest>=40,'breathing rests between cycles')
assert(motion.breathing(100,42,100)==0,'a newly idle dwarf starts at normal height')
assert(motion.breathing(peak_tick,42,peak_tick-10)<max,'breathing fades in')
assert(different_phase,'neighboring dwarves breathe out of phase')
print('PASS: idle breathing expansion, fade-in, and independent unit phases')
