
#ifndef MCPSP_WORLD_LEVEL_TILE_NETHER_PORTAL_H
#define MCPSP_WORLD_LEVEL_TILE_NETHER_PORTAL_H

#include "world/level/tile/tile.h"

struct World;
class Entity;

class NetherPortalTile : public Tile {
public:
    explicit NetherPortalTile(unsigned char id_) : Tile(id_) { randomTicks = true; }

    void entityInside(World* w, int x, int y, int z, Entity* e);
    void randomTick(World* w, int x, int y, int z);
    bool mayPlace(World* w, int x, int y, int z, int face);
    bool mayPlace(World* w, int x, int y, int z);
    Drop getResource(int data);
};

// Tries to ignite a portal using the obsidian block clicked at (x,y,z) as part of
// its frame. Returns true if a valid frame was found and filled with portal blocks.
bool tryLightNetherPortal(World* w, int x, int y, int z);

// Looks for an existing portal within `radius` blocks of (x,y,z) in the currently
// loaded world (horizontally, scanning a small vertical band). Returns true and
// fills outX/outY/outZ with a portal block position if one is found.
bool findNearestPortal(World* w, int x, int y, int z, int radius, int* outX, int* outY, int* outZ);

// Builds a fresh, minimal (4x5 obsidian frame / 2x3 opening) lit portal near
// (x,y,z), picking a reasonably flat spot, and returns the position of the portal
// block the player should be placed on/in. Returns false if no reasonable spot
// could be found.
bool buildPortalNear(World* w, int x, int y, int z, int* outX, int* outY, int* outZ);

// Re-checks the obsidian frame around a lit portal block; if the frame has been
// broken (an obsidian block removed), extinguishes every portal block that was
// part of it. Called lazily from randomTick rather than every game tick.
void checkPortalFrameIntegrity(World* w, int x, int y, int z);

#endif
