#include "world/level/tile/nether_portal.h"
#include "world/level/world.h"
#include "world/level/chunk/chunk.h"
#include "world/level/dimension_travel.h"
#include "world/entity/entity.h"
#include "world/entity/player.h"

#include <stdlib.h>

// How many consecutive ticks a player has to stand in a portal before it
// actually triggers the dimension change (matches roughly ~0.75s), and how
// long the cooldown after arriving lasts so the player doesn't immediately
// bounce back through the portal they just stepped out of.
#define PORTAL_TRIGGER_TICKS  15
#define PORTAL_COOLDOWN_TICKS 100

// Largest span (in blocks) a portal frame's floor/pillar walk is allowed to
// take along either axis before giving up. Keeps a malformed or missing frame
// from scanning forever; well below the world size so it never matters for a
// real frame.
#define PORTAL_MAX_SPAN 21

void NetherPortalTile::entityInside(World* w, int x, int y, int z, Entity* e) {
    (void)x; (void)y; (void)z;
    if (!e || !e->isPlayer()) return;
    Player* p = (Player*)e;

    if (p->portalCooldownTicks > 0) {
        p->inPortalTicks = 0;
        return;
    }

    if (p->lastPortalTouchTick >= 0 && w->time > p->lastPortalTouchTick + 1) {
        // Gap since the last tick we touched a portal block: restart the count
        // instead of accumulating stale contact from a previous, unrelated visit.
        p->inPortalTicks = 0;
    }
    p->lastPortalTouchTick = w->time;
    p->inPortalTicks++;

    if (p->inPortalTicks >= PORTAL_TRIGGER_TICKS) {
        p->inPortalTicks = 0;
        p->portalCooldownTicks = PORTAL_COOLDOWN_TICKS;
        requestDimensionTravel(otherDimension(activeDimension()));
    }
}

void NetherPortalTile::randomTick(World* w, int x, int y, int z) {
    checkPortalFrameIntegrity(w, x, y, z);
}

bool NetherPortalTile::mayPlace(World*, int, int, int, int) { return false; }
bool NetherPortalTile::mayPlace(World*, int, int, int) { return false; }
Drop NetherPortalTile::getResource(int) { Drop d = {0, 0, 0}; return d; }

// ---------------------------------------------------------------------------
// Frame detection / ignition
// ---------------------------------------------------------------------------

// The frame lies in one of two vertical planes:
//   alongX == true : the plane is X/Y at a fixed Z (portal faces north/south)
//   alongX == false: the plane is Z/Y at a fixed X (portal faces east/west)
// (a, b) are in-plane coordinates (a = X or Z, b = Y); c is the fixed coord.
static inline unsigned char blockAt(World* w, bool alongX, int a, int b, int c) {
    return alongX ? worldBlock(w, a, b, c) : worldBlock(w, c, b, a);
}

static inline void setPortalAt(World* w, bool alongX, int a, int b, int c) {
    unsigned char axisData = alongX ? PORTAL_AXIS_X : PORTAL_AXIS_Z;
    if (alongX) worldSetBlockAndData(w, a, b, c, BLOCK_NETHER_PORTAL, axisData);
    else        worldSetBlockAndData(w, c, b, a, BLOCK_NETHER_PORTAL, axisData);
}

static inline bool isAirOrPortal(unsigned char id) {
    return id == BLOCK_AIR || id == BLOCK_NETHER_PORTAL;
}

// Walks the frame itself rather than flood-filling the interior: find the
// floor by walking down through air, find the side pillars by walking left
// and right along that floor row, then walk upward re-checking both pillars
// and the top beam. This never looks at anything beyond the obsidian ring, so
// -- like vanilla -- it works the same whether the portal sits in a tiny nook
// or in the middle of a huge open cavern.
static bool tryLightAxis(World* w, bool alongX, int a0, int b0, int c0) {
    static const int DA[4] = {1, -1, 0, 0};
    static const int DB[4] = {0, 0, 1, -1};

    for (int dir = 0; dir < 4; dir++) {
        int sa = a0 + DA[dir], sb = b0 + DB[dir];
        if (blockAt(w, alongX, sa, sb, c0) != BLOCK_AIR) continue;

        // Floor: walk down from the seed cell through air/portal.
        int bottomB = sb;
        int steps = 0;
        while (steps < PORTAL_MAX_SPAN && isAirOrPortal(blockAt(w, alongX, sa, bottomB - 1, c0))) {
            bottomB--; steps++;
        }
        if (steps >= PORTAL_MAX_SPAN) continue; // never hit bottom -- not a frame

        // Side pillars: walk left/right along the floor row.
        int leftA = sa;
        while (sa - leftA < PORTAL_MAX_SPAN && isAirOrPortal(blockAt(w, alongX, leftA - 1, bottomB, c0)))
            leftA--;
        if (sa - leftA >= PORTAL_MAX_SPAN) continue;

        int rightA = sa;
        while (rightA - sa < PORTAL_MAX_SPAN && isAirOrPortal(blockAt(w, alongX, rightA + 1, bottomB, c0)))
            rightA++;
        if (rightA - sa >= PORTAL_MAX_SPAN) continue;

        int width = rightA - leftA + 1;
        if (width < 2) continue;

        if (blockAt(w, alongX, leftA - 1, bottomB, c0) != BLOCK_OBSIDIAN) continue;
        if (blockAt(w, alongX, rightA + 1, bottomB, c0) != BLOCK_OBSIDIAN) continue;

        bool floorOk = true;
        for (int a = leftA; a <= rightA && floorOk; a++)
            if (blockAt(w, alongX, a, bottomB - 1, c0) != BLOCK_OBSIDIAN) floorOk = false;
        if (!floorOk) continue;

        // Height: walk up, requiring the interior stays clear across the full
        // width and both pillars stay obsidian at every row.
        int height = 0;
        while (height < PORTAL_MAX_SPAN) {
            int row = bottomB + height;
            bool rowOk = true;
            for (int a = leftA; a <= rightA && rowOk; a++)
                if (!isAirOrPortal(blockAt(w, alongX, a, row, c0))) rowOk = false;
            if (rowOk)
                rowOk = blockAt(w, alongX, leftA - 1, row, c0) == BLOCK_OBSIDIAN &&
                        blockAt(w, alongX, rightA + 1, row, c0) == BLOCK_OBSIDIAN;
            if (!rowOk) break;
            height++;
        }
        if (height < 3) continue;

        // Top beam.
        int topRow = bottomB + height;
        bool topOk = true;
        for (int a = leftA; a <= rightA && topOk; a++)
            if (blockAt(w, alongX, a, topRow, c0) != BLOCK_OBSIDIAN) topOk = false;
        if (!topOk) continue;

        for (int b = bottomB; b < bottomB + height; b++)
            for (int a = leftA; a <= rightA; a++)
                setPortalAt(w, alongX, a, b, c0);
        return true;
    }
    return false;
}

bool tryLightNetherPortal(World* w, int x, int y, int z) {
    if (worldBlock(w, x, y, z) != BLOCK_OBSIDIAN) return false;
    if (tryLightAxis(w, true, x, y, z)) return true;   // frame in the X/Y plane
    if (tryLightAxis(w, false, z, y, x)) return true;  // frame in the Z/Y plane
    return false;
}

// ---------------------------------------------------------------------------
// Frame integrity (extinguish on broken obsidian)
// ---------------------------------------------------------------------------

// Flood-fills the connected portal blocks starting at (x,y,z) -- bounded by
// PORTAL_MAX_SPAN in each direction, same as ignition -- and checks whether
// every cell immediately touching that patch on the plane's left/right/top/
// bottom is still obsidian. If any of it is missing, the whole connected
// patch of portal blocks is cleared back to air, matching vanilla's
// "any frame block gone -> the whole portal goes dark" behavior.
void checkPortalFrameIntegrity(World* w, int x, int y, int z) {
    unsigned char data = worldData(w, x, y, z);
    bool alongX = (data == PORTAL_AXIS_X);

    int a0 = alongX ? x : z;
    int c0 = alongX ? z : x;
    int b0 = y;

    // Flood-fill the connected portal patch in-plane.
    static const int MAXCELLS = PORTAL_MAX_SPAN * PORTAL_MAX_SPAN;
    int cellA[MAXCELLS], cellB[MAXCELLS];
    int count = 0;
    int loA = a0, hiA = a0, loB = b0, hiB = b0;

    int stackA[MAXCELLS], stackB[MAXCELLS];
    int sp = 0;
    stackA[sp] = a0; stackB[sp] = b0; sp++;

    while (sp > 0) {
        sp--;
        int a = stackA[sp], b = stackB[sp];
        if (a < a0 - PORTAL_MAX_SPAN || a > a0 + PORTAL_MAX_SPAN) continue;
        if (b < b0 - PORTAL_MAX_SPAN || b > b0 + PORTAL_MAX_SPAN) continue;

        bool seen = false;
        for (int i = 0; i < count; i++)
            if (cellA[i] == a && cellB[i] == b) { seen = true; break; }
        if (seen) continue;

        if (blockAt(w, alongX, a, b, c0) != BLOCK_NETHER_PORTAL) continue;
        if (count >= MAXCELLS) break;

        cellA[count] = a; cellB[count] = b; count++;
        if (a < loA) loA = a; if (a > hiA) hiA = a;
        if (b < loB) loB = b; if (b > hiB) hiB = b;

        static const int DA[4] = {1, -1, 0, 0};
        static const int DB[4] = {0, 0, 1, -1};
        for (int dir = 0; dir < 4 && sp < MAXCELLS - 1; dir++) {
            stackA[sp] = a + DA[dir]; stackB[sp] = b + DB[dir]; sp++;
        }
    }
    if (count == 0) return;

    bool intact =
        blockAt(w, alongX, loA - 1, loB, c0) == BLOCK_OBSIDIAN &&
        blockAt(w, alongX, hiA + 1, loB, c0) == BLOCK_OBSIDIAN &&
        blockAt(w, alongX, loA - 1, hiB, c0) == BLOCK_OBSIDIAN &&
        blockAt(w, alongX, hiA + 1, hiB, c0) == BLOCK_OBSIDIAN;
    for (int a = loA; a <= hiA && intact; a++) {
        if (blockAt(w, alongX, a, loB - 1, c0) != BLOCK_OBSIDIAN) intact = false;
        if (blockAt(w, alongX, a, hiB + 1, c0) != BLOCK_OBSIDIAN) intact = false;
    }
    for (int b = loB; b <= hiB && intact; b++) {
        if (blockAt(w, alongX, loA - 1, b, c0) != BLOCK_OBSIDIAN) intact = false;
        if (blockAt(w, alongX, hiA + 1, b, c0) != BLOCK_OBSIDIAN) intact = false;
    }
    if (intact) return;

    for (int i = 0; i < count; i++) {
        if (alongX) worldSetBlockAndData(w, cellA[i], cellB[i], c0, BLOCK_AIR, 0);
        else        worldSetBlockAndData(w, c0, cellB[i], cellA[i], BLOCK_AIR, 0);
    }
}

// ---------------------------------------------------------------------------
// Finding / building a destination portal
// ---------------------------------------------------------------------------

bool findNearestPortal(World* w, int x, int y, int z, int radius, int* outX, int* outY, int* outZ) {
    int x0 = x - radius, x1 = x + radius;
    int z0 = z - radius, z1 = z + radius;
    if (x0 < 0) x0 = 0;
    if (z0 < 0) z0 = 0;
    if (x1 >= WORLD_W) x1 = WORLD_W - 1;
    if (z1 >= WORLD_D) z1 = WORLD_D - 1;

    int bestDist2 = -1, bx = 0, by = 0, bz = 0;
    for (int xx = x0; xx <= x1; xx++) {
        for (int zz = z0; zz <= z1; zz++) {
            for (int yy = 1; yy < WORLD_H - 1; yy++) {
                if (worldBlock(w, xx, yy, zz) != BLOCK_NETHER_PORTAL) continue;
                int dx = xx - x, dy = yy - y, dz = zz - z;
                int d2 = dx * dx + dy * dy + dz * dz;
                if (bestDist2 < 0 || d2 < bestDist2) {
                    bestDist2 = d2; bx = xx; by = yy; bz = zz;
                }
            }
        }
    }
    if (bestDist2 < 0) return false;
    *outX = bx; *outY = by; *outZ = bz;
    return true;
}

bool buildPortalNear(World* w, int cx, int cy, int cz, int* outX, int* outY, int* outZ) {
    int by = cy;
    if (by < 5) by = 5;
    if (by > WORLD_H - 10) by = WORLD_H - 10;

    for (int r = 0; r <= 24; r++) {
        for (int dx = -r; dx <= r; dx++) {
            for (int dz = -r; dz <= r; dz++) {
                if (abs(dx) != r && abs(dz) != r) continue; // walk the ring only
                int bx = cx + dx, bz = cz + dz;
                if (bx < 2 || bx >= WORLD_W - 2 || bz < 2 || bz >= WORLD_D - 2) continue;

                unsigned char floorBlock = worldBlock(w, bx + 1, by - 1, bz);
                if (floorBlock == BLOCK_AIR || isLiquidId(floorBlock)) continue;

                bool clear = true;
                for (int xx = 0; xx < 4 && clear; xx++) {
                    for (int yy = 0; yy < 5 && clear; yy++) {
                        bool border = (xx == 0 || xx == 3 || yy == 0 || yy == 4);
                        if (border) continue;
                        if (worldBlock(w, bx + xx, by + yy, bz) != BLOCK_AIR) clear = false;
                    }
                }
                if (!clear) continue;

                for (int xx = 0; xx < 4; xx++) {
                    for (int yy = 0; yy < 5; yy++) {
                        bool border = (xx == 0 || xx == 3 || yy == 0 || yy == 4);
                        if (border) worldSetBlockAndData(w, bx + xx, by + yy, bz, BLOCK_OBSIDIAN, 0);
                    }
                }
                for (int xx = 1; xx <= 2; xx++)
                    for (int yy = 1; yy <= 3; yy++)
                        worldSetBlockAndData(w, bx + xx, by + yy, bz, BLOCK_NETHER_PORTAL, PORTAL_AXIS_X);

                *outX = bx + 1; *outY = by + 1; *outZ = bz;
                return true;
            }
        }
    }
    return false;
}
