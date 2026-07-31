#include "world/level/levelgen/level_source.h"
#include "world/level/world.h"
#include "world/level/chunk/chunk.h"
#include "world/level/levelgen/mcpegen.h"
#include "world/level/levelgen/nethergen.h"
#include "world/level/levelgen/gen_features.h"
#include "world/level/storage/level_storage.h"

#include <pspkernel.h>
#include <cstring>

namespace {

class RandomLevelSource : public LevelSource {
public:
    void buildTerrain(World* w, long seed) {

        worldGenerateMCPE(w, seed, LevelStorage::getActiveGenMask());
        worldSettleLiquids(w);
    }
    const char* label() const { return "Old"; }
};

class NetherLevelSource : public LevelSource {
public:
    void buildTerrain(World* w, long seed) {

        // Every lava block nethergen places is written as a calm/source
        // block (blockPut never touches a section's data, and freshly
        // allocated sections start zeroed) rather than a scheduled-tick
        // "flowing" one, so there's nothing left in tickNextTickList
        // afterward -- unlike the overworld generator, no separate
        // worldSettleLiquids() pass is needed here.
        worldGenerateNether(w, seed, LevelStorage::getActiveGenMask());
    }
    const char* label() const { return "Nether"; }
};

class FlatLevelSource : public LevelSource {
public:
    void buildTerrain(World* w, long ) {

        unsigned char col[WORLD_H];
        std::memset(col, BLOCK_AIR, sizeof(col));
        col[0] = BLOCK_BEDROCK;
        col[1] = BLOCK_DIRT;
        col[2] = BLOCK_DIRT;
        col[3] = BLOCK_GRASS;

        for (int z = 0; z < WORLD_D; z++) {
            for (int x = 0; x < WORLD_W; x++) blockColumnPut(w, x, z, col);

            g_terrainProgress = (z * 50) / WORLD_D;

            if ((z & 15) == 0) sceKernelDelayThread(100);
        }
        g_terrainProgress = 50;
    }

    bool spawnsMobs() const { return false; }

    bool supportsGenFeatures() const { return false; }

    int forcedGameType() const { return 1; }
    const char* label() const { return "Flat"; }
};

RandomLevelSource s_random;
NetherLevelSource s_nether;
FlatLevelSource   s_flat;

}

LevelSource& levelSourceFor(int worldType) {

    if (worldType == WORLD_TYPE_FLAT)   return (LevelSource&)s_flat;
    if (worldType == WORLD_TYPE_NETHER) return (LevelSource&)s_nether;
    return (LevelSource&)s_random;
}

LevelSource& activeLevelSource() {
    return levelSourceFor(LevelStorage::getActiveWorldType());
}
