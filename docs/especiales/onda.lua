-- Onda: aparta a todos los que están cerca y repara un poco el coche propio.

ammo = 3
reload = 5
range = 15

local ready = false     -- Lo que se guarda aquí dura toda la partida

function fire()
    local mine = me()
    for _, car in ipairs(cars()) do
        local d = distance(mine, car)
        if d < 20 then
            local k = 14 / math.max(d, 1)
            push(car, (car.x - mine.x) * k, 7, (car.z - mine.z) * k)
            hurt(car, 40)
        end
    end
    repair(mine, 60)
    explode{ x = mine.x, y = mine.y, z = mine.z, radius = 0 }
    ready = false
    after(reload, function() ready = true end)
end

function update()       -- Opcional: 60 veces por segundo
    if ready then
        ready = false
        say("onda lista")
    end
end
