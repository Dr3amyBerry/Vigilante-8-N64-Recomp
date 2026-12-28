-- Enjambre: cinco misiles que salen en abanico y persiguen a los rivales.

ammo = 3        -- Disparos que trae
reload = 3      -- Segundos entre uno y otro
range = 60      -- Metros a los que tiene sentido usarla

-- El rival más cercano a un sitio
local function nearest(place)
    local best, far
    for _, car in ipairs(cars()) do
        local d = distance(place, car)
        if not best or d < far then best, far = car, d end
    end
    return best
end

function fire()
    for i = -2, 2 do
        shoot{
            angle = i * 12, lift = 15,  -- Grados a la derecha y hacia arriba
            speed = 28, damage = 35, life = 5,
            model = "missile",
            step = function(shot)       -- Se llama 60 veces por segundo
                if shot.life < 4.6 then -- Primero se abren y luego giran
                    turn(shot, nearest(shot), 3)
                end
            end,
        }
    end
    sound("missile")
end
