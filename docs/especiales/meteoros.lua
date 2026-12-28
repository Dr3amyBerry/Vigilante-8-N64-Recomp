-- Lluvia de meteoros sobre el rival al que apuntas.

ammo = 2
reload = 6
range = 80

function fire()
    local rival = target()
    if not rival then
        say("sin objetivo")
        return false                -- No gasta munición
    end
    local x, z = rival.x, rival.z
    for i = 1, 10 do
        after(0.5 + i * 0.25, function()
            shoot{
                x = x + math.random(-12, 12), z = z + math.random(-12, 12), y = ground(x, z) + 40,
                vx = 0, vy = -25, vz = 0,
                gravity = 10, damage = 0, size = 1, explosion = false,
                model = "fireball",
                hit = function(shot)
                    explode{ x = shot.x, y = shot.y, z = shot.z, radius = 9, damage = 45, push = 10 }
                end,
            }
        end)
    end
    say("cuidado arriba")
end
