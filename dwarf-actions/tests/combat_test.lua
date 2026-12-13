local root=...
local target={id=42,pos={x=11,y=20,z=30}}
local df={
    unit_action_type={Attack=1,Move=2,Dodge=3,Jump=4},inv_item_role_type={Weapon=1},
    announcement_type={COMBAT_DODGE=1,COMBAT_JUMP_DODGE_STRIKE=2,COMBAT_PARRY=3,
        COMBAT_BLOCK=4,COMBAT_EVENT_ATTACK_INTERRUPTED=5,COMBAT_STRIKE_DETAILS_2=6},
    item_type={WEAPON=1,SHIELD=2},
    item_weaponst={is_instance=function() return true end},
    item_toolst={is_instance=function() return false end},
    unit={find=function(id) return id==42 and target or nil end},
}
local env=setmetatable({df=df},{__index=_G})
assert(loadfile(root..'/shared/combat.lua','t',env))()
local attack={id=7,type=1,data={attack={target_unit_id=42,attack_item_id=8,attack_id=0,timer1=30,timer2=20}}}
local raw={verb_2nd='hack',edged=true,contact=40000,penetration=6000}
local attacks=setmetatable({[0]=raw},{__len=function() return 1 end})
local weapon={id=8,subtype={attacks=attacks},getType=function() return df.item_type.WEAPON end}
local unit={id=5,pos={x=10,y=20,z=30},actions={attack},inventory={{mode=1,item=weapon}}}
local data=attack.data.attack
for verb,kind in pairs{hack='slash',stab='thrust',bash='impact',lash='lash'} do
    raw.verb_2nd=verb
    assert(assert(env.sample(unit,nil,10)).kind==kind)
end
data.attack_id=1
assert(not env.sample(unit,nil,10),'An unknown weapon attack index must not invent an effect')
data.attack_id=0
raw.verb_2nd='hack'
local pose=assert(env.sample(unit,nil,10))
assert(pose.tool==8 and pose.target==42 and pose.phase==0 and pose.direction==1 and pose.kind=='slash')
data.timer1=12
pose=assert(env.sample(unit,pose,28))
assert(pose.phase>0 and pose.phase<.5 and env.attack_angle(pose)<0)
unit.actions={}
assert(not env.sample(unit,pose,29),'An interrupted preparation should not turn into a strike')
unit.actions={attack}
data.timer1=1
pose=assert(env.sample(unit,pose,39))
assert(pose.phase==.5 and env.attack_angle(pose)==11600)
unit.actions={}
assert(env.sample(unit,pose,41).phase>.5,'Recovery should survive the engine removing the attack slot')
assert(not env.sample(unit,pose,56),'Recovery must end')
unit.actions={attack}
target.pos.z=31
assert(not env.sample(unit,nil,54),'An adjacent floor must not trigger a swing')
target.pos={x=10,y=20,z=30}
assert(not env.sample(unit,nil,54),'An ambiguous same-tile target must not trigger a swing')
target.pos={x=9,y=21,z=30}
pose=assert(env.sample(unit,nil,54))
assert(pose.direction==-3 and env.attack_angle(pose)==-11600)
unit.actions[2]={type=df.unit_action_type.Dodge}
local cancelled,dodge=env.sample(unit,pose,54)
assert(env.dodging(unit) and not cancelled and dodge)
unit.actions[2].type=df.unit_action_type.Jump
assert(select(2,env.sample(unit,pose,54)),'jump also takes priority over a strike')
unit.actions[2]=nil
assert(not env.dodging(unit))
unit.inventory[1].mode=2
assert(not env.sample(unit,nil,55),'The actual attack item must still be wielded')
local hit=assert(env.reaction({x=10,y=20,z=30},{x=11,y=20,z=30},60))
local angle,dx,dy,tint=env.hit_pose(hit,63)
assert(angle>8000 and dx>100 and dy==0 and tint>100)
local _,farther,_,late=env.hit_pose(hit,71)
assert(farther<dx and late==0)
assert(not env.hit_pose(hit,76))
local miss=assert(env.reaction({x=10,y=20,z=30},{x=11,y=20,z=30},60,true))
local tilt,slide,y,flash=env.hit_pose(miss,62)
assert(tilt==0 and slide==65 and y==0 and flash==0)
assert(not env.hit_pose(miss,70))
assert(not env.reaction({x=10,y=20,z=30},{x=10,y=20,z=30},60))
assert(env.report_outcome{type=6,text='The Axedwarf attacks but misses!'}=='miss')
assert(env.report_outcome{type=6,text='The axedwarf misses the goblin!'}=='miss')
assert(not env.report_outcome{type=6,text='The axedwarf misses, but collides with the goblin!'})
assert(env.report_outcome{type=6,text='斧矮人攻击，但没有击中！'}=='miss')
assert(env.report_outcome{type=1,text='The axedwarf misses the goblin!'}=='miss')
assert(env.report_outcome{type=1,text='The goblin dodges!'}=='dodge')
assert(env.report_outcome{type=2,text='The target jumps away!'}=='dodge')
assert(env.report_outcome{type=4,text='The Axedwarf attacks but misses!'}=='prevented')
assert(not env.report_outcome{type=6,text='The attack strikes the armor.'})
assert(env.strike_alpha(.2)==0 and env.strike_alpha(.5)==240)
assert(env.strike_alpha(.72)>0 and env.strike_alpha(.8)==0)
local tip,travel=env.thrust_effect(.50)
local fade,advanced=env.thrust_effect(.62)
assert(tip==246 and travel>0 and travel<1000 and advanced==1000 and fade>0 and fade<tip)
assert(env.thrust_effect(.44)==0 and env.thrust_effect(.69)==0)
print('PASS: whole-sprite strike, confirmed contact, miss slide and vanilla dodge precedence')
