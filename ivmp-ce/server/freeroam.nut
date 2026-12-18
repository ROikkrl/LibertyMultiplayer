// SPDX-License-Identifier: GPL-3.0-only

local vehicles = [
    [27, 869.55, -501.45, 14.52, 188.0, 0, 0],
    [50, -132.01, 1641.56, 19.87, 181.00, 63, 0],
    [27, -128.55, 1640.66, 19.62, 181.96, 0, 0],
    [37, -121.84, 1641.14, 19.01, 178.39, 28, 28]
];
local spawned = [];

function createFreeRoamVehicles()
{
    foreach (car in vehicles)
        spawned.append(createVehicle(car[0], car[1], car[2], car[3],
            0.0, 0.0, car[4], car[5], car[6], 0, 0, 180000));
}

function removeFreeRoamVehicles()
{
    foreach (id in spawned)
        deleteVehicle(id);
    spawned.clear();
}

function configureFreeRoamSpawn(playerId, name)
{
    setPlayerSpawnLocation(playerId, 870.25, -498.25, 14.52, 188.0);
}

addEvent("scriptInit", createFreeRoamVehicles);
addEvent("scriptExit", removeFreeRoamVehicles);
addEvent("playerConnect", configureFreeRoamSpawn);
