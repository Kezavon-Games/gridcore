-- Synthetic environments for the script replay test (not game data).
function random_removal(list) return table.remove(list, 1) end

-- one random tile a call: 1 damage; blocks spawns there
Env_Test = {}
function Env_Test:new(o)
	o = o or {}
	setmetatable(o, self)
	self.__index = self
	return o
end
function Env_Test:ApplyEffect()
	self.CurrentAttack = random_removal(self.Locations)
	local fx = SkillEffect()
	fx:AddDamage(SpaceDamage(self.CurrentAttack, 1))
	Board:AddEffect(fx)
	Board:BlockSpawn(self.CurrentAttack, 1)
	return #self.Locations > 0
end

-- all tiles to water, in random order
Env_Flood = Env_Test:new()
function Env_Flood:ApplyEffect()
	local tiles = {}
	for i, v in ipairs(self.Locations) do tiles[i] = v end
	local fx = SkillEffect()
	while #tiles > 0 do
		local d = SpaceDamage(random_removal(tiles))
		d.iTerrain = 3
		fx:AddDamage(d)
	end
	Board:AddEffect(fx)
	return false
end

-- plan: two random tiles of the row, blocked for spawns; a random mode
function random_bool() return false end
function Env_Test:Plan()
	local tiles = { Point(0, 0), Point(1, 0), Point(2, 0) }
	self.Planned = { random_removal(tiles), random_removal(tiles) }
	for _, p in ipairs(self.Planned) do Board:BlockSpawn(p, 1) end
	self.Locations = self.Planned
	self.Mode = random_bool(2) and 1 or 2
	return false
end

-- mission end: one script row per enemy (Board:GetEnemyCount), then 1 damage at Target
Mission_EnvTest = Env_Test:new()
function Mission_EnvTest:MissionEnd()
	local fx = SkillEffect()
	for _ = 1, Board:GetEnemyCount() do fx:AddScript("gc_x = 1") end
	fx:AddDamage(SpaceDamage(self.Target, 1))
	Board:AddEffect(fx)
end

-- a mission hook: EggCount random tiles of the row not taken yet
-- (zone:index(random_int(size) + 1)), one row each
function Mission_EnvTest:UpdateSpawning()
	local fx, used = SkillEffect(), {}
	if self.Vek then Board:SpawnPawn(PAWN_FACTORY:CreatePawn(self.Vek)) end -- the engine picks the tile
	for _ = 1, self.EggCount do
		local zone = PointList()
		for x = 0, 2 do if not used[x] then zone:push_back(Point(x, 0)) end end
		local p = zone:index(random_int(zone:size()) + 1)
		used[p.x] = true
		fx:AddDamage(SpaceDamage(p, 0))
	end
	for x = 0, 2 do if Board:IsSpawning(Point(x, 0)) then fx:AddDamage(SpaceDamage(Point(x, 0), 0)) end end
	Board:AddEffect(fx)
end
