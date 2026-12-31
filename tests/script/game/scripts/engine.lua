-- Synthetic test of engine functions (not game data).
StubbedEngineCall(1, 2)
StubbedEngineCall()
p = Point(3, -1)
px, py = p.x, p.y
dir = GetWorkingDir()
sx, sy = ScreenSizeX(), ScreenSizeY()
add = Point(1, 2) + Point(3, 5)
sub = Point(5, 5) - Point(1, 2)
mul = Point(1, 2) * 3
mul_float = Point(1, 2) * 1.5
eq, ne = Point(1, 2) == Point(1, 2), Point(1, 2) == Point(2, 1)
str = Point(1, 2):GetString()
default = Point()
rounded = Point(1.5, 2)
round_a, round_b = Point(2.5, -1.5), Point(0.4, -0.6)
round_c, round_d = Point(-2.5, 1.6), Point(0.5, -0.5)
copy = Point(Point(1, 2))
written = Point(1, 2); written.x = 7
written_float = Point(1, 2); written_float.x = 2.5
other = Point(1, 2); other.z = 4; other_z = other.z
fresh_z = Point(1, 2).z
global_z = z
ptype = type(Point(1, 2))
method_type = type(Point(1, 2).GetLuaString)
ok_neg, err_neg = pcall(function() return -Point(1, 2) end)
ok_div, err_div = pcall(function() return Point(4, 2) / 2 end)
ok_lt, err_lt = pcall(function() return Point(1, 2) < Point(2, 3) end)
ok_ts, err_ts = pcall(function() return tostring(Point(1, 2)) end)
ok_pmul, err_pmul = pcall(function() return Point(1, 2) * Point(1, 2) end)
ok_nmul = pcall(function() return 2 * Point(1, 2) end)
ok_one, err_one = pcall(function() return Point(5) end)
lua_str = Point(1, 2):GetLuaString()
manhattan = Point(1, 2):Manhattan(Point(4, 6))
ok_le, err_le = pcall(function() return Point(1, 2) <= Point(2, 3) end)
d = SpaceDamage(Point(1, 2), 3)
d_fields = { d.loc.x, d.loc.y, d.iDamage, d.iPush, d.iFire, d.iSmoke, d.iTerrain, d.iAcid, d.iFrozen, d.iShield,
             d.iCrack, d.iInjure }
d_flags = { d.bHide, d.bEvacuate, d.sAnimation, d.fDelay }
dtype = type(d)
d_dir = SpaceDamage(Point(1, 2), 3, 1).iPush
d.sAnimation = "test"
d_anim = d.sAnimation
d.iDamage = 1.5
d_written = d.iDamage
d.zzz = 1
d_other, d_unknown = d.zzz, d.yyy
d.loc.x = 5
d_loc_ref = d.loc
arg = Point(1, 2); d_arg = SpaceDamage(arg, 3); arg.x = 5
d0 = SpaceDamage()
d0_loc, d0_damage = d0.loc, d0.iDamage
dn = SpaceDamage(5)
dn_loc, dn_damage = dn.loc, dn.iDamage
dp_damage = SpaceDamage(Point(1, 2)).iDamage
df_damage = SpaceDamage(Point(1, 2), 1.5).iDamage
d0_hide, d0_push, dp_loc = SpaceDamage().bHide, SpaceDamage(5).iPush, SpaceDamage(Point(3, 4)).loc
ok_dbad = pcall(function() d.iDamage = "x" end)
ok_move, err_move = pcall(function() return d:IsMovement() end)
e = SkillEffect()
e_owner, e_sound, e_origin = e.iOwner, e.impact_sound, e.piOrigin
e_sizes = { e.effect:size(), e.q_effect:size() }
added = SpaceDamage(Point(1, 2), 3, 1)
e:AddDamage(added)
added.iDamage = 7
e:AddQueuedDamage(SpaceDamage(Point(5, 6), 2))
item = e.effect:index(1)
e_after = { e.effect:size(), e.q_effect:size(), item.iDamage, item.iPush, item.loc.x, e.q_effect:index(1).loc.y }
ok_idx0, err_idx0 = pcall(function() return e.effect:index(0) end)
em = SkillEffect()
em:AddMelee(Point(1, 1), SpaceDamage(Point(1, 2), 2, 2))
em:AddProjectile(SpaceDamage(Point(3, 4), 1), "shot", 0)
em:AddQueuedArtillery(SpaceDamage(Point(5, 6), 1), "upshot")
em:AddAnimation(Point(7, 1), "anim")
copies = { em.effect:size(), em.q_effect:size(), em.effect:index(1).iDamage, em.effect:index(2).loc.y,
           em.q_effect:index(1).loc.x, em.effect:index(3).loc.x, em.effect:index(3).iDamage, em.effect:index(3).iPush }
anim_name = em.effect:index(3).sAnimation
ok_melee, err_melee = pcall(function() e:AddMelee(Point(1, 1)) end)
ok_air, err_air = pcall(function() e:AddAirstrike(Point(1, 1)) end)
local ea = SkillEffect()
ea:AddAirstrike(Point(4, 3), "plane")
local a1, a2 = ea.effect:index(1), ea.effect:index(2)
airstrike = { ea.effect:size(), a1.loc.x, a1.loc.y, a1.fDelay, a1.bHide and 1 or 0, a2.loc.x, a2.loc.y, a2.fDelay * 8,
              a2.bHide and 1 or 0 }
-- G4 step 6: iOwner takes an integer (ENV_EFFECT); other writes are not measured
local eo = SkillEffect()
eo.iOwner = -10
e_owner_set = eo.iOwner
ok_owner_frac, err_owner_frac = pcall(function() eo.iOwner = 1.5 end)
ok_sound_set, err_sound_set = pcall(function() eo.impact_sound = {} end) -- not a string
eo.piOrigin = Point(2, 3) -- accepted (Env_Volcano); a read is not measured
ok_origin_read, err_origin_read = pcall(function() return eo.piOrigin end)
ok_origin_num, err_origin_num = pcall(function() eo.piOrigin = 5 end)
eo.impact_sound = "/impact/test" -- accepted (FlyingSpawns); a read is not measured
ok_sound_read, err_sound_read = pcall(function() return eo.impact_sound end)
ok_sound_num, err_sound_num = pcall(function() eo.impact_sound = 5 end)
local se = SoundEffect(Point(4, 1), "sound")
sound_effect = { se.loc.x, se.loc.y, se.iDamage, se.iPush }
sound_name = se.sSound
eb = SkillEffect()
eb:AddBounce(Point(5, 4), 2.5)
eb:AddDelay(1.5)
eb:AddBoardShake(1.5)
eb:AddBurst(Point(5, 2), "burst", 4)
eb:AddVoice("voice", -1)
eb:AddEmitter(Point(3, 3), "wind")
local path = PointList()
path:push_back(Point(1, 1)); path:push_back(Point(1, 2)); path:push_back(Point(1, 3))
eb:AddCharge(path, -1)
eb:AddTeleport(Point(2, 2), Point(2, 1), 0)
eb:AddLeap(path, -1)
local before_empty = eb.effect:size()
eb:AddCharge(PointList(), -1)  -- an empty path: no row (v32 probe)
empty_charge_rows = eb.effect:size() - before_empty
local function r(i) return eb.effect:index(i) end
built_text = { r(1).sScript, r(3).sScript, r(4).sScript, r(5).sScript, r(6).sAnimation, r(9).sImageMark,
               r(11).sImageMark }
built_nums = { eb.effect:size(), r(1).loc.x, r(2).fDelay * 10, r(2).bHide and 1 or 0, r(7).fDelay,
               r(7):MoveStart().y, r(7):MoveEnd().y, r(8):MoveEnd().y, r(8).fDelay, r(11).loc.y, r(12):MoveEnd().y }
built_move = r(7):IsMovement()
pl = PointList()
pl_before = { pl:size(), pl:empty() }
pl:push_back(Point(1, 2)); pl:push_back(Point(3, 4))
pl_after = { pl:size(), pl:empty(), pl:index(1).x, pl:index(2).x, pl:back().x }
pe = PointList()
pe:push_back(Point(0, 0)); pe:push_back(Point(0, 1)); pe:push_back(Point(1, 1)); pe:push_back(Point(0, 2))
local erase_rets = select("#", pe:erase(1))
pe:erase(2)
pe_erased = { pe:size(), pe:index(1).y, pe:index(2).y, erase_rets }
ok_erase_out = pcall(function() pe:erase(3) end)
o2, o3, o5 = Objective("t", 1), Objective("t", 1, 2), Objective("t", 3)
o_fields = { o2.rep, o2.potential, o2.category, o3.potential }
o_text = o2.text
o5_potential = o5.potential
o2.category = 2; o2.text = "w"; o2.zzz = 1
o_written = { o2.category, o2.zzz }
o_wtext, o_unknown = o2.text, o2.yyy
r4, rp, rf = Rect2D(1, 2, 3, 4), Rect2D(Point(1, 2), Point(3, 4)), Rect2D(1.5, 2.5, -0.5, 177.5)
r0 = Rect2D()
rpw = Rect2D(Point(1, 2), 3, 4)
r_fields = { r4.x, r4.y, r4.w, r4.h, rp.x, rp.y, rp.w, rp.h, rf.x, rf.y, rf.w, rf.h, r0.x, r0.y, r0.w, r0.h, rpw.x, rpw.y, rpw.w, rpw.h }
color_type = type(GL_Color(10, 20, 30, 0.5))
ok_color = pcall(function() return GL_Color(10, 20, 30).r end)
region_type = type(RegionInfo(Point(1, 2), Point(3, 4), 5))
local rumble = { strong = JoyRumble(0.35, 250), over = JoyRumble(3, 99999) }
function GetRumble(name) return rumble[name] or JoyRumble(0, 0) end
ok_rumble = pcall(function() return JoyRumble(0.5) end)
skill_name = PilotSkill("a", "b").name
tip_value = TipData("a", "b").value
list_type = type(PointList())
b = Button(Rect2D(1180, 882, 200, 40), "Label_Test", 602)
b_fields = { b.pos.x, b.pos.y, b.hitstats.x, b.hitstats.y, b.hitstats.w, b.hitstats.h }
b_label, b_image = b.label, b.image
bi = Button("ui/x", Point(1810, 285), false)
bi_fields = { bi.pos.x, bi.pos.y, bi.hitstats.x, bi.hitstats.y, bi.hitstats.w, bi.hitstats.h }
bi_label, bi_image = bi.label, bi.image
bi2_x = Button("ui/x", Point(3, 4)).pos.x
br2 = Button(Rect2D(5, 6, 130, 55), "")
br2_fields = { br2.pos.x, br2.hitstats.w, br2.hitstats.h }
b0 = Button()
b0_fields = { b0.pos.x, b0.pos.y, b0.hitstats.x, b0.hitstats.y }
b0_text = b0.label .. "|" .. b0.image
ok_b0w = pcall(function() return b0.hitstats.w end)
rr = Rect2D(Rect2D(1, 2, 3, 4))
rr_fields = { rr.x, rr.y, rr.w, rr.h }
tx = Text("Ach_Test", Point(64, 20), 12, 3)
tx_fields = { tx.pos.x, tx.pos.y, tx.size, tx.width }
tx_text = tx.text
tx.width = 340
tx_width = tx.width
ok_txw = pcall(function() tx.width = 1.5 end)
ok_txs = pcall(function() tx.size = 3 end)
ok_tx1 = pcall(function() return Text("Ach_Test") end)
ri = {}
for i = 1, 200 do
  local a, b = random_int(3), random_int(2, 5)
  ri.lo3 = math.min(ri.lo3 or a, a); ri.hi3 = math.max(ri.hi3 or a, a)
  ri.lo25 = math.min(ri.lo25 or b, b); ri.hi25 = math.max(ri.hi25 or b, b)
  if random_bool(2) then ri.yes = (ri.yes or 0) + 1 end
  if random_bool(8) then ri.yes8 = (ri.yes8 or 0) + 1 end
  if not random_bool(1) then ri.no1 = 1 end
end
ri.zero, ri.one = random_int(0), random_int(1)
ok_rb0 = pcall(function() return random_bool(0) end)
release, difficulty = IsRelease(), GetDifficulty()
already_defined = "script value"
