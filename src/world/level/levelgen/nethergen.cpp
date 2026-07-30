#include "world/level/levelgen/nethergen.h"
#include "world/level/levelgen/ImprovedNoise.h"
#include "world/level/levelgen/Random.h"
#include "world/level/world.h"

#include <pspkernel.h>
#include <pspthreadman.h>
#include <math.h>

// A genuine 3D density field, evaluated on a sparse coarse grid and expanded
// with the same trilinear interpolation trick McpeGen::prepareChunk() uses
// for the overworld (see mcpegen.cpp) -- cheap enough for the PSP while still
// giving connected caverns of varying size and wall thickness, instead of a
// single flat-topped void. The field is heavily biased towards "solid" near
// the bedrock floor/ceiling and left to the noise in between, which is the
// same overall shape the original Nether generator used: a mostly-solid
// density function that caves get carved out of, rather than two independent
// floor/ceiling height surfaces.
//
// No biomes, no fortresses, no soul sand -- this is a starting point.

#define NCELL_W 4
#define NCELL_H 8

static const int NETHER_LAVA_LEVEL   = 24;
static const int NETHER_FLOOR_MARGIN = 4; // bedrock cap thickness at the bottom
static const int NETHER_CEIL_MARGIN  = 4; // bedrock cap thickness at the top

// Both octaves are plain ImprovedNoise (Ken Perlin's "improved noise"), whose
// output is bounded to roughly [-1, 1] per call, so the combined + biased
// result stays in a small, predictable range -- important since we can't
// compile-test this on real hardware to recalibrate constants by eye.
static float densityAt(ImprovedNoise& nA, ImprovedNoise& nB, float gx, float gy, float gz) {
    float fa = 1.0f / 40.0f;
    float fb = 1.0f / 13.0f;
    float a = nA.getValue(gx * fa, gy * fa * 1.5f, gz * fa);
    float b = nB.getValue(gx * fb + 91.7f, gy * fb, gz * fb + 41.3f);
    float n = a * 0.75f + b * 0.35f;

    float lo = NETHER_FLOOR_MARGIN + 2.0f;
    float hi = (WORLD_H - NETHER_CEIL_MARGIN) - 2.0f;
    float mid = (lo + hi) * 0.5f;
    float half = (hi - lo) * 0.5f;
    float t = (gy - mid) / half;   // -1 near the floor band, +1 near the ceiling band
    if (t < -1.0f) t = -1.0f;
    if (t > 1.0f) t = 1.0f;
    float edge = fabsf(t);         // 0 at mid-height, 1 at floor/ceiling
    float bias = edge * edge * edge * 3.2f - 0.55f;

    return n + bias; // > 0 => solid netherrack
}

bool netherInitTerrain(World* w, long seed) {
    if (!worldAllocArrays(w)) return false;
    w->dimension = DIM_NETHER;

    Random randA((long)((unsigned int)seed * 30011u + 7u));
    ImprovedNoise noiseA(&randA);
    Random randB((long)((unsigned int)seed * 65599u + 13u));
    ImprovedNoise noiseB(&randB);

    const int xChunks = 16 / NCELL_W;          // 4 coarse cells per 16-wide chunk
    const int xSize = xChunks + 1;             // 5 corners
    const int ySize = WORLD_H / NCELL_H + 1;   // 17 corners
    const int zSize = xSize;

    float* buf = new float[xSize * ySize * zSize];

    for (int cx = 0; cx < WORLD_CHUNKS_X; cx++) {
        for (int cz = 0; cz < WORLD_CHUNKS_Z; cz++) {
            int baseX = cx * 16, baseZ = cz * 16;

            int p = 0;
            for (int xx = 0; xx < xSize; xx++)
                for (int zz = 0; zz < zSize; zz++)
                    for (int yy = 0; yy < ySize; yy++)
                        buf[p++] = densityAt(noiseA, noiseB,
                                              (float)(baseX + xx * NCELL_W),
                                              (float)(yy * NCELL_H),
                                              (float)(baseZ + zz * NCELL_W));

            for (int xc = 0; xc < xChunks; xc++) {
                for (int zc = 0; zc < xChunks; zc++) {
                    for (int yc = 0; yc < WORLD_H / NCELL_H; yc++) {
                        float yStep = 1.0f / NCELL_H;
                        float s0 = buf[((xc + 0) * zSize + (zc + 0)) * ySize + (yc + 0)];
                        float s1 = buf[((xc + 0) * zSize + (zc + 1)) * ySize + (yc + 0)];
                        float s2 = buf[((xc + 1) * zSize + (zc + 0)) * ySize + (yc + 0)];
                        float s3 = buf[((xc + 1) * zSize + (zc + 1)) * ySize + (yc + 0)];

                        float s0a = (buf[((xc + 0) * zSize + (zc + 0)) * ySize + (yc + 1)] - s0) * yStep;
                        float s1a = (buf[((xc + 0) * zSize + (zc + 1)) * ySize + (yc + 1)] - s1) * yStep;
                        float s2a = (buf[((xc + 1) * zSize + (zc + 0)) * ySize + (yc + 1)] - s2) * yStep;
                        float s3a = (buf[((xc + 1) * zSize + (zc + 1)) * ySize + (yc + 1)] - s3) * yStep;

                        for (int y = 0; y < NCELL_H; y++) {
                            float xStep = 1.0f / NCELL_W;
                            float _s0 = s0, _s1 = s1;
                            float _s0a = (s2 - s0) * xStep;
                            float _s1a = (s3 - s1) * xStep;

                            for (int x = 0; x < NCELL_W; x++) {
                                float zStep = 1.0f / NCELL_W;
                                float val = _s0;
                                float vala = (_s1 - _s0) * zStep;

                                for (int z = 0; z < NCELL_W; z++) {
                                    int gx = baseX + xc * NCELL_W + x;
                                    int gz = baseZ + zc * NCELL_W + z;
                                    int gy = yc * NCELL_H + y;

                                    unsigned char id;
                                    if (gy < NETHER_FLOOR_MARGIN || gy >= WORLD_H - NETHER_CEIL_MARGIN) {
                                        id = BLOCK_BEDROCK;
                                    } else if (val > 0.0f) {
                                        id = BLOCK_NETHERRACK;
                                    } else if (gy <= NETHER_LAVA_LEVEL) {
                                        id = BLOCK_CALM_LAVA;
                                    } else {
                                        id = BLOCK_AIR;
                                    }
                                    w->blocks[worldIndex(gx, gy, gz)] = id;

                                    val += vala;
                                }
                                _s0 += _s0a;
                                _s1 += _s1a;
                            }
                            s0 += s0a; s1 += s1a; s2 += s2a; s3 += s3a;
                        }
                    }
                }
            }
        }
        g_terrainProgress = (cx * 55) / WORLD_CHUNKS_X;
        sceKernelDelayThread(100);
    }
    delete[] buf;

    // Glowstone on cave ceilings: a cheap dice roll, but only where a solid
    // netherrack block is directly above -- so clusters actually hang off a
    // surface instead of floating loose in open air like the old pass did.
    Random detail(seed ^ 0x1234567L);
    for (int x = 1; x < WORLD_W - 1; x++) {
        for (int z = 1; z < WORLD_D - 1; z++) {
            for (int y = NETHER_LAVA_LEVEL + 1; y < WORLD_H - NETHER_CEIL_MARGIN - 1; y++) {
                int idx = worldIndex(x, y, z);
                if (w->blocks[idx] != BLOCK_AIR) continue;
                if (w->blocks[worldIndex(x, y + 1, z)] != BLOCK_NETHERRACK) continue;
                if (detail.nextInt(300) == 0) w->blocks[idx] = BLOCK_GLOWSTONE;
            }
        }
        if ((x & 31) == 0) {
            g_terrainProgress = 55 + (x * 15) / WORLD_W;
            sceKernelDelayThread(100);
        }
    }

    worldSettleLiquids(w);
    g_terrainProgress = 85;
    worldInitLight(w);
    g_terrainProgress = 100;
    w->lightReady = true;
    return true;
}
