#include "world/level/levelgen/nethergen.h"
#include "world/level/levelgen/features.h"
#include "world/level/levelgen/gen_features.h"
#include "world/level/levelgen/PerlinNoise.h"
#include "world/level/levelgen/Random.h"
#include "world/level/world.h"

#include <math.h>
#include <string.h>
#include <pspkernel.h>

#define NETHER_PI 3.14159265f

// ---------------------------------------------------------------------------
// Terrain density field
//
// Ported from ChunkProviderHell173.generateTerrainNoise / generateBareTerrain
// (Beta 1.7.3). Same terrainNoise1/2/3 blend used by the overworld generator
// (see McpeGen::getHeights), but shaped by a second pair of fields --
// terrainNoise4/5 -- that carve the nether's open caverns and low bedrock
// ceiling instead of falling off into open sky, and a different final
// density->block mapping (netherrack above the density surface, a lava sea
// below a fixed height, air everywhere else).
// ---------------------------------------------------------------------------

struct NetherGen {
    Random random;
    PerlinNoise terrainNoise1Gen, terrainNoise2Gen, terrainNoise3Gen;
    PerlinNoise terrainNoise4Gen, terrainNoise5Gen;
    PerlinNoise sandAndGravelNoiseGen; // shared generator, reused for both fields (matches Java)
    PerlinNoise heightNoiseGen;

    float* terrainNoise1; float* terrainNoise2; float* terrainNoise3;
    float* terrainNoise4; float* terrainNoise5;
    float soulSandNoise[256];
    float gravelNoise[256];
    float heightNoise[256];

    explicit NetherGen(long seed)
      : random(seed),
        terrainNoise1Gen(&random, 8), terrainNoise2Gen(&random, 16), terrainNoise3Gen(&random, 16),
        terrainNoise4Gen(&random, 10), terrainNoise5Gen(&random, 16),
        sandAndGravelNoiseGen(&random, 4), heightNoiseGen(&random, 4),
        terrainNoise1(0), terrainNoise2(0), terrainNoise3(0), terrainNoise4(0), terrainNoise5(0) {}

    ~NetherGen() {
        delete[] terrainNoise1; delete[] terrainNoise2; delete[] terrainNoise3;
        delete[] terrainNoise4; delete[] terrainNoise5;
    }

    // xSize/zSize are the noise-cell grid (5x5 for a 4x4-cell chunk, matching
    // the overworld's NCELL_W=4 interpolation grid); ySize spans the full
    // world height at cell resolution (17 cells covering 128 blocks / 8).
    void generateBareTerrain(World* w, int chunkX, int chunkZ) {
        const int cellsXZ = 4;   // horizontal interpolation cells per chunk
        const int cellsY  = 8;   // vertical blocks per Y noise-cell
        const int xSize = cellsXZ + 1;
        const int ySize = 17;    // (128 / 8) + 1
        const int zSize = cellsXZ + 1;

        const float d0 = 684.412f;
        const float d1 = 2053.236f;
        const int startX = chunkX * cellsXZ, startZ = chunkZ * cellsXZ;

        terrainNoise4 = terrainNoise4Gen.getRegion(terrainNoise4, (float)startX, 0.0f, (float)startZ,
                                                   xSize, 1, zSize, 1.0f, 0.0f, 1.0f);
        terrainNoise5 = terrainNoise5Gen.getRegion(terrainNoise5, (float)startX, 0.0f, (float)startZ,
                                                   xSize, 1, zSize, 100.0f, 0.0f, 100.0f);
        terrainNoise1 = terrainNoise1Gen.getRegion(terrainNoise1, (float)startX, 0.0f, (float)startZ,
                                                   xSize, ySize, zSize, d0 / 80.0f, d1 / 60.0f, d0 / 80.0f);
        terrainNoise2 = terrainNoise2Gen.getRegion(terrainNoise2, (float)startX, 0.0f, (float)startZ,
                                                   xSize, ySize, zSize, d0, d1, d0);
        terrainNoise3 = terrainNoise3Gen.getRegion(terrainNoise3, (float)startX, 0.0f, (float)startZ,
                                                   xSize, ySize, zSize, d0, d1, d0);

        // adouble1: fixed per-Y-cell falloff, cosine-shaped through the middle
        // with a cubic ceiling/floor pull-down near the top and bottom few
        // cells -- this is what keeps the nether's bedrock shell closed
        // instead of opening into sky like the overworld does.
        float yFalloff[ySize];
        for (int i2 = 0; i2 < ySize; i2++) {
            yFalloff[i2] = cosf((float)i2 * NETHER_PI * 6.0f / (float)ySize) * 2.0f;
            float d2 = (float)i2;
            if (i2 > ySize / 2) d2 = (float)(ySize - 1 - i2);
            if (d2 < 4.0f) {
                d2 = 4.0f - d2;
                yFalloff[i2] -= d2 * d2 * d2 * 10.0f;
            }
        }

        float density[(cellsXZ + 1) * (cellsXZ + 1) * ySize];
        int k1 = 0, l1 = 0;
        for (int i2 = 0; i2 < xSize; i2++) {
            for (int j2 = 0; j2 < zSize; j2++) {
                float d3 = (terrainNoise4[l1] + 256.0f) / 512.0f;
                if (d3 > 1.0f) d3 = 1.0f;

                float d4 = 0.0f;
                float d5 = terrainNoise5[l1] / 8000.0f;
                if (d5 < 0.0f) d5 = -d5;
                d5 = d5 * 3.0f - 3.0f;
                if (d5 < 0.0f) {
                    d5 /= 2.0f;
                    if (d5 < -1.0f) d5 = -1.0f;
                    d5 /= 1.4f;
                    d5 /= 2.0f;
                    d3 = 0.0f;
                } else {
                    if (d5 > 1.0f) d5 = 1.0f;
                    d5 /= 6.0f;
                }
                d3 += 0.5f;
                d5 = d5 * (float)ySize / 16.0f;
                l1++;

                for (int k2 = 0; k2 < ySize; k2++) {
                    float d6;
                    float d7 = yFalloff[k2];
                    float d8 = terrainNoise2[k1] / 512.0f;
                    float d9 = terrainNoise3[k1] / 512.0f;
                    float d10 = (terrainNoise1[k1] / 10.0f + 1.0f) / 2.0f;

                    if (d10 < 0.0f)      d6 = d8;
                    else if (d10 > 1.0f) d6 = d9;
                    else                 d6 = d8 + (d9 - d8) * d10;

                    d6 -= d7;

                    if (k2 > ySize - 4) {
                        float slide = (float)(k2 - (ySize - 4)) / 3.0f;
                        d6 = d6 * (1.0f - slide) + -10.0f * slide;
                    }
                    if ((float)k2 < d4) {
                        float slide = (d4 - (float)k2) / 4.0f;
                        if (slide < 0.0f) slide = 0.0f;
                        if (slide > 1.0f) slide = 1.0f;
                        d6 = d6 * (1.0f - slide) + -10.0f * slide;
                    }

                    density[k1] = d6;
                    k1++;
                }
            }
        }

        // Quadrilinear-interpolate the 5x5x17 density cells across the full
        // 16x128x16 chunk column, exactly like McpeGen::prepareChunk does for
        // the overworld -- but writing netherrack / lava / air instead of
        // stone / water / air, and with a fixed lava-sea cutoff at y<32
        // instead of the overworld's sea level.
        const int LAVA_SEA_TOP = 32;
        for (int i1 = 0; i1 < cellsXZ; i1++) {
            for (int j1 = 0; j1 < cellsXZ; j1++) {
                for (int k1i = 0; k1i < 16; k1i++) { // 16 vertical Y-noise-cells (128/8)
                    float d0i = 0.125f;
                    float dd1 = density[((i1 + 0) * zSize + j1 + 0) * ySize + k1i + 0];
                    float dd2 = density[((i1 + 0) * zSize + j1 + 1) * ySize + k1i + 0];
                    float dd3 = density[((i1 + 1) * zSize + j1 + 0) * ySize + k1i + 0];
                    float dd4 = density[((i1 + 1) * zSize + j1 + 1) * ySize + k1i + 0];
                    float dd5 = (density[((i1 + 0) * zSize + j1 + 0) * ySize + k1i + 1] - dd1) * d0i;
                    float dd6 = (density[((i1 + 0) * zSize + j1 + 1) * ySize + k1i + 1] - dd2) * d0i;
                    float dd7 = (density[((i1 + 1) * zSize + j1 + 0) * ySize + k1i + 1] - dd3) * d0i;
                    float dd8 = (density[((i1 + 1) * zSize + j1 + 1) * ySize + k1i + 1] - dd4) * d0i;

                    for (int l1i = 0; l1i < 8; l1i++) {
                        float d9i = 0.25f;
                        float d10i = dd1, d11i = dd2;
                        float d12i = (dd3 - dd1) * d9i;
                        float d13i = (dd4 - dd2) * d9i;

                        for (int i2i = 0; i2i < 4; i2i++) {
                            int gx = chunkX * 16 + i1 * 4 + i2i;
                            int gy = k1i * 8 + l1i;
                            float d14i = 0.25f;
                            float d15i = d10i;
                            float d16i = (d11i - d10i) * d14i;

                            for (int k2i = 0; k2i < 4; k2i++) {
                                int gz = chunkZ * 16 + j1 * 4 + k2i;

                                unsigned char id = BLOCK_AIR;
                                if (gy < LAVA_SEA_TOP) id = BLOCK_LAVA;
                                if (d15i > 0.0f)       id = BLOCK_NETHERRACK;

                                blockPut(w, gx, gy, gz, id);
                                d15i += d16i;
                            }
                            d10i += d12i;
                            d11i += d13i;
                        }
                        dd1 += dd5; dd2 += dd6; dd3 += dd7; dd4 += dd8;
                    }
                }
            }
        }
    }

    // Ported from ChunkProviderHell173.generateBiomeTerrain: scatters soul
    // sand and gravel patches near the lava-sea surface, caps the world with
    // a jittered bedrock shell top and bottom, and otherwise leaves solid
    // netherrack as netherrack.
    void generateBiomeTerrain(World* w, int chunkX, int chunkZ) {
        const int seaLevel = 64; // matches Java's fixed b0=64 reference height
        const float d0 = 0.03125f;

        float* ssn = soulSandNoise;
        sandAndGravelNoiseGen.getRegion(ssn, (float)(chunkX * 16), (float)(chunkZ * 16), 0.0f,
                                        16, 16, 1, d0, d0, 1.0f);
        float* grv = gravelNoise;
        sandAndGravelNoiseGen.getRegion(grv, (float)(chunkX * 16), 109.0134f, (float)(chunkZ * 16),
                                        16, 1, 16, d0, 1.0f, d0);
        float* hn = heightNoise;
        heightNoiseGen.getRegion(hn, (float)(chunkX * 16), (float)(chunkZ * 16), 0.0f,
                                 16, 16, 1, d0 * 2.0f, d0 * 2.0f, d0 * 2.0f);

        for (int k = 0; k < 16; k++) {
            for (int l = 0; l < 16; l++) {
                bool soulSandHere = (ssn[k + l * 16] + random.nextFloat() * 0.2f) > 0.0f;
                bool gravelHere   = (grv[k + l * 16] + random.nextFloat() * 0.2f) > 0.0f;
                int  patchDepth   = (int)(hn[k + l * 16] / 3.0f + 3.0f + random.nextFloat() * 0.25f);

                int gx = chunkX * 16 + k, gz = chunkZ * 16 + l;

                unsigned char col[WORLD_H];
                blockColumnGet(w, gx, gz, col);

                int run = -1;
                unsigned char topBlock = BLOCK_NETHERRACK;
                unsigned char fillBlock = BLOCK_NETHERRACK;

                for (int y = 127; y >= 0; y--) {
                    if (y >= 127 - random.nextInt(5)) {
                        col[y] = BLOCK_BEDROCK;
                    } else if (y <= 0 + random.nextInt(5)) {
                        col[y] = BLOCK_BEDROCK;
                    } else {
                        unsigned char b3 = col[y];
                        if (b3 == BLOCK_AIR) {
                            run = -1;
                        } else if (b3 == BLOCK_NETHERRACK) {
                            if (run == -1) {
                                if (patchDepth <= 0) {
                                    topBlock = BLOCK_AIR;
                                    fillBlock = BLOCK_NETHERRACK;
                                } else if (y >= seaLevel - 4 && y <= seaLevel + 1) {
                                    topBlock = BLOCK_NETHERRACK;
                                    fillBlock = BLOCK_NETHERRACK;
                                    if (gravelHere)   { topBlock = BLOCK_GRAVEL; fillBlock = BLOCK_NETHERRACK; }
                                    if (soulSandHere) { topBlock = BLOCK_SOUL_SAND; fillBlock = BLOCK_SOUL_SAND; }
                                }
                                if (y < seaLevel && topBlock == BLOCK_AIR) {
                                    topBlock = BLOCK_LAVA;
                                }
                                run = patchDepth;
                                col[y] = (y >= seaLevel - 1) ? topBlock : fillBlock;
                            } else if (run > 0) {
                                run--;
                                col[y] = fillBlock;
                            }
                        }
                    }
                }
                blockColumnPut(w, gx, gz, col);
            }
        }
    }
};

// ---------------------------------------------------------------------------
// Cave carving
//
// Ported from MapGenCavesHell173: same worm-tunnel geometry as the overworld
// carver (caves.cpp), but only ever hollows out BLOCK_NETHERRACK -- it never
// touches the lava sea (lava isn't in the replaceable set) and aborts a
// tunnel segment outright if it detects lava nearby, matching the Java
// carver's `Material.LAVA` liquid-stop check (the overworld carver's
// equivalent check stops on water instead).
// ---------------------------------------------------------------------------

static void netherCaveAddTunnel(World* w, Random& parentRandom, int xOffs, int zOffs,
                                float xCave, float yCave, float zCave,
                                float thickness, float yRot, float xRot,
                                int step, int dist, float yScale) {
    float xMid = (float)(xOffs * 16 + 8);
    float zMid = (float)(zOffs * 16 + 8);

    float yRota = 0, xRota = 0;
    Random random(parentRandom.nextLong());

    if (dist <= 0) {
        int maxDist = 8 * 16 - 16;
        dist = maxDist - random.nextInt(maxDist / 4);
    }
    bool singleStep = false;
    if (step == -1) { step = dist / 2; singleStep = true; }

    int splitPoint = random.nextInt(dist / 2) + dist / 4;
    bool steep = random.nextInt(6) == 0;

    for (; step < dist; step++) {
        float rad = 1.5f + sinf(step * NETHER_PI / dist) * thickness;
        float yRad = rad * yScale;

        float xc = cosf(xRot), xs = sinf(xRot);
        xCave += cosf(yRot) * xc;
        yCave += xs;
        zCave += sinf(yRot) * xc;

        xRot *= steep ? 0.92f : 0.7f;
        xRot += xRota * 0.1f;
        yRot += yRota * 0.1f;
        xRota *= 0.90f; yRota *= 0.75f;
        xRota += (random.nextFloat() - random.nextFloat()) * random.nextFloat() * 2;
        yRota += (random.nextFloat() - random.nextFloat()) * random.nextFloat() * 4;

        if (!singleStep && step == splitPoint && thickness > 1) {
            netherCaveAddTunnel(w, random, xOffs, zOffs, xCave, yCave, zCave,
                                random.nextFloat() * 0.5f + 0.5f, yRot - NETHER_PI / 2, xRot / 3, step, dist, 1.0f);
            netherCaveAddTunnel(w, random, xOffs, zOffs, xCave, yCave, zCave,
                                random.nextFloat() * 0.5f + 0.5f, yRot + NETHER_PI / 2, xRot / 3, step, dist, 1.0f);
            return;
        }
        if (!singleStep && random.nextInt(4) == 0) continue;

        {
            float xd = xCave - xMid, zd = zCave - zMid;
            float remaining = (float)(dist - step);
            float rr = (thickness + 2) + 16;
            if (xd * xd + zd * zd - (remaining * remaining) > rr * rr) return;
        }

        if (xCave < xMid - 16 - rad * 2 || zCave < zMid - 16 - rad * 2 ||
            xCave > xMid + 16 + rad * 2 || zCave > zMid + 16 + rad * 2) continue;

        int x0 = (int)floorf(xCave - rad) - xOffs * 16 - 1;
        int x1 = (int)floorf(xCave + rad) - xOffs * 16 + 1;
        int y0 = (int)floorf(yCave - yRad) - 1;
        int y1 = (int)floorf(yCave + yRad) + 1;
        int z0 = (int)floorf(zCave - rad) - zOffs * 16 - 1;
        int z1 = (int)floorf(zCave + rad) - zOffs * 16 + 1;

        if (x0 < 0) x0 = 0;
        if (x1 > 16) x1 = 16;
        if (y0 < 1) y0 = 1;
        if (y1 > 120) y1 = 120;
        if (z0 < 0) z0 = 0;
        if (z1 > 16) z1 = 16;

        bool detectedLava = false;
        for (int xx = x0; !detectedLava && xx < x1; xx++) {
            for (int zz = z0; !detectedLava && zz < z1; zz++) {
                for (int yy = y1 + 1; !detectedLava && yy >= y0 - 1; yy--) {
                    if (yy >= 0 && yy < WORLD_H &&
                        isLavaId(worldBlock(w, xOffs * 16 + xx, yy, zOffs * 16 + zz))) {
                        detectedLava = true;
                    }
                    if (yy != y0 - 1 && xx != x0 && xx != x1 - 1 && zz != z0 && zz != z1 - 1) yy = y0;
                }
            }
        }
        if (detectedLava) continue;

        for (int xx = x0; xx < x1; xx++) {
            float xd = ((xx + xOffs * 16 + 0.5f) - xCave) / rad;
            for (int zz = z0; zz < z1; zz++) {
                float zd = ((zz + zOffs * 16 + 0.5f) - zCave) / rad;
                if (xd * xd + zd * zd >= 1) continue;
                int gx = xOffs * 16 + xx, gz = zOffs * 16 + zz;
                for (int yy = y1 - 1; yy >= y0; yy--) {
                    float yd = (yy + 0.5f - yCave) / yRad;
                    if (yd > -0.7f && xd * xd + yd * yd + zd * zd < 1) {
                        unsigned char block = worldBlock(w, gx, yy, gz);
                        if (block == BLOCK_NETHERRACK) {
                            blockPut(w, gx, yy, gz, BLOCK_AIR);
                        }
                    }
                }
            }
        }
        if (singleStep) break;
    }
}

static void netherCaveAddRoom(World* w, Random& random, int xOffs, int zOffs,
                              float xRoom, float yRoom, float zRoom) {
    netherCaveAddTunnel(w, random, xOffs, zOffs, xRoom, yRoom, zRoom,
                        1 + random.nextFloat() * 6, 0, 0, -1, -1, 0.5f);
}

// Matches MapGenCavesHell173.generate: rarer than the overworld carver (1-in-5
// chance of any caves at all per chunk, vs the overworld's unconditional
// per-chunk roll), and each cave system starts with at most one room.
static void netherCaveAddFeature(World* w, Random& random, int x, int z, int xOffs, int zOffs) {
    int caves = random.nextInt(random.nextInt(random.nextInt(10) + 1) + 1);
    if (random.nextInt(5) != 0) caves = 0;

    for (int cave = 0; cave < caves; cave++) {
        float xCave = (float)(x * 16 + random.nextInt(16));
        float yCave = (float)random.nextInt(128);
        float zCave = (float)(z * 16 + random.nextInt(16));

        int tunnels = 1;
        if (random.nextInt(4) == 0) {
            netherCaveAddRoom(w, random, xOffs, zOffs, xCave, yCave, zCave);
            tunnels += random.nextInt(4);
        }
        for (int i = 0; i < tunnels; i++) {
            float yRot = random.nextFloat() * NETHER_PI * 2;
            float xRot = ((random.nextFloat() - 0.5f) * 2) / 8;
            float thickness = random.nextFloat() * 2 + random.nextFloat();
            netherCaveAddTunnel(w, random, xOffs, zOffs, xCave, yCave, zCave, thickness, yRot, xRot, 0, 0, 1.0f);
        }
    }
}

static void netherCaveFeature(World* w, long worldSeed, int chunkX, int chunkZ) {
    Random random(worldSeed);
    long xScale = random.nextLong() / 2 * 2 + 1;
    long zScale = random.nextLong() / 2 * 2 + 1;

    const int r = 8;
    for (int x = chunkX - r; x <= chunkX + r; x++) {
        if (x < 0 || x >= WORLD_CHUNKS_X) continue;
        for (int z = chunkZ - r; z <= chunkZ + r; z++) {
            if (z < 0 || z >= WORLD_CHUNKS_Z) continue;
            random.setSeed((x * xScale + z * zScale) ^ worldSeed);
            netherCaveAddFeature(w, random, x, z, chunkX, chunkZ);
        }
    }
}

// ---------------------------------------------------------------------------
// Top-level driver
// ---------------------------------------------------------------------------

void worldGenerateNether(World* w, long seed, int genMask) {
    const bool doCaves = genFeatureEnabled(genMask, GEN_FEATURE_CAVES);

    NetherGen* g = new NetherGen(seed);
    int totalChunks = WORLD_CHUNKS_X * WORLD_CHUNKS_Z;
    int doneChunks = 0;

    for (int cz = 0; cz < WORLD_CHUNKS_Z; cz++) {
        for (int cx = 0; cx < WORLD_CHUNKS_X; cx++) {
            // Ported directly from generateUnpopulatedChunkData's per-chunk
            // seeding -- note this uses different mix constants than the
            // overworld's per-chunk seed (that's not a bug: vanilla's
            // ChunkProviderHell173 uses its own constants, distinct from
            // ChunkProviderGenerate's).
            g->random.setSeed((long)cx * 341873128712L + (long)cz * 132897987541L);

            g->generateBareTerrain(w, cx, cz);
            g->generateBiomeTerrain(w, cx, cz);

            if (doCaves) netherCaveFeature(w, seed, cx, cz);

            doneChunks++;
            g_terrainProgress = (doneChunks * 50) / totalChunks;

            sceKernelDelayThread(100);
        }
    }

    delete g;
}
