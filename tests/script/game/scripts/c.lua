order[#order + 1] = "c"
-- G7: an image offset table, as the game sets one (probe --locations test)
if rawget(_G, "Point") then rawset(_G, "Location", { ["combat/test_tile.png"] = Point(-28, 1) }) end
-- G7: an animation table entry, as the game sets one (probe --anims test)
rawset(_G, "ANIMS", { Test = setmetatable({ Image = "combat/test_tile.png", PosX = -14.5, NumFrames = 2 },
                                          { __index = { Loop = true, Time = 0.3 } }) })
-- G7: a pawn type with an image, as the game defines one (probe --pawns test)
rawset(_G, "TestPawn", { Image = "Test", Health = 2, ImageOffset = 1 })
