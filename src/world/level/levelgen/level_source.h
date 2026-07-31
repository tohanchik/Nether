
#ifndef MCPSP_WORLD_LEVEL_LEVELGEN_LEVEL_SOURCE_H
#define MCPSP_WORLD_LEVEL_LEVELGEN_LEVEL_SOURCE_H

struct World;

enum { WORLD_TYPE_OLD = 0, WORLD_TYPE_FLAT = 1, WORLD_TYPE_NETHER = 2, WORLD_TYPE_COUNT = 3 };

// Dimension identifiers, independent of world generator type (a saved nether
// dimension is still loaded rather than regenerated, but it's still
// conceptually "the nether" for portal/sky-fog purposes either way).
enum { DIM_OVERWORLD = 0, DIM_NETHER = 1 };

class LevelSource {
public:
    virtual ~LevelSource() {}

    virtual void buildTerrain(World* w, long seed) = 0;

    virtual bool spawnsMobs() const { return true; }

    virtual bool supportsGenFeatures() const { return true; }

    virtual int forcedGameType() const { return -1; }

    virtual const char* label() const = 0;
};

LevelSource& levelSourceFor(int worldType);

LevelSource& activeLevelSource();

#endif
