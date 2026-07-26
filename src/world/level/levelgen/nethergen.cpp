#include "world/level/levelgen/nethergen.h"
#include "world/level/levelgen/ImprovedNoise.h"
#include "world/level/levelgen/Random.h"
#include "world/level/world.h"

#include <pspkernel.h>
#include <pspthreadman.h>

// Kept deliberately simple compared to the overworld generator: two 2D noise
// fields carve a wavy floor and ceiling out of a solid netherrack block,
// leaving an open cavern between them (flooded with lava near the bottom),
// and a cheap dice-roll pass adds pockets/blobs and glowstone so it doesn't
// read as perfectly flat. No biomes, no fortresses, no soul sand -- this is a
// starting point, not a 1:1 recreation.

static const int NETHER_LAVA_LEVEL = 24;

bool netherInitTerrain(World* w, long seed) {
    if (!worldAllocArrays(w)) return false;
    w->dimension = DIM_NETHER;

    Random floorRand((long)((unsigned int)seed * 30011u + 7u));
    ImprovedNoise floorNoise(&floorRand);
    Random ceilRand((long)((unsigned int)seed * 65599u + 13u));
    ImprovedNoise ceilNoise(&ceilRand);

    const float freq = 1.0f / 96.0f;

    for (int x = 0; x < WORLD_W; x++) {
        for (int z = 0; z < WORLD_D; z++) {
            float fn = floorNoise.getValue(x * freq, z * freq);
            float cn = ceilNoise.getValue(x * freq + 500.0f, z * freq + 500.0f);

            int floorY = 30 + (int)(fn * 18.0f);
            int ceilY  = WORLD_H - 30 + (int)(cn * 18.0f);
            if (floorY < 6) floorY = 6;
            if (ceilY > WORLD_H - 6) ceilY = WORLD_H - 6;
            if (ceilY < floorY + 6) ceilY = floorY + 6;

            for (int y = 0; y < WORLD_H; y++) {
                unsigned char id;
                if (y <= 1 || y >= WORLD_H - 2) {
                    id = BLOCK_BEDROCK;
                } else if (y > floorY && y < ceilY) {
                    id = (y <= NETHER_LAVA_LEVEL) ? BLOCK_CALM_LAVA : BLOCK_AIR;
                } else {
                    id = BLOCK_NETHERRACK;
                }
                w->blocks[worldIndex(x, y, z)] = id;
            }
        }
        if ((x & 15) == 0) {
            g_terrainProgress = (x * 40) / WORLD_W;
            sceKernelDelayThread(100);
        }
    }

    // Second pass: roughen the cavern boundary a little and hang some
    // glowstone off ceilings, purely by dice roll (cheap, no extra noise).
    Random detail(seed ^ 0x1234567L);
    for (int x = 1; x < WORLD_W - 1; x++) {
        for (int z = 1; z < WORLD_D - 1; z++) {
            for (int y = 6; y < WORLD_H - 6; y++) {
                int idx = worldIndex(x, y, z);
                unsigned char id = w->blocks[idx];
                if (id == BLOCK_NETHERRACK) {
                    if (detail.nextInt(60) == 0) w->blocks[idx] = BLOCK_AIR;
                } else if (id == BLOCK_AIR) {
                    if (detail.nextInt(400) == 0) {
                        w->blocks[idx] = BLOCK_NETHERRACK;
                    } else if (y > NETHER_LAVA_LEVEL && detail.nextInt(2500) == 0 &&
                               w->blocks[worldIndex(x, y + 1, z)] == BLOCK_NETHERRACK) {
                        w->blocks[idx] = BLOCK_GLOWSTONE;
                    }
                }
            }
        }
        if ((x & 31) == 0) {
            g_terrainProgress = 40 + (x * 20) / WORLD_W;
            sceKernelDelayThread(100);
        }
    }

    worldSettleLiquids(w);
    g_terrainProgress = 70;
    worldInitLight(w);
    g_terrainProgress = 100;
    w->lightReady = true;
    return true;
}
