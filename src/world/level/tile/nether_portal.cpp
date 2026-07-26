#include "world/level/tile/nether_portal.h"
#include "world/level/world.h"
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

// Largest interior span (in blocks) a portal frame is allowed to have along
// either axis. Kept well below the world size; a flood fill that grows past
// this bails out as "not a valid frame" rather than scanning forever.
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
        int target = (w->dimension == DIM_NETHER) ? DIM_OVERWORLD : DIM_NETHER;
        requestDimensionTravel(target);
    }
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

struct PortalCell { short a, b; };

static bool cellListHas(const PortalCell* list, int n, int a, int b) {
    for (int i = 0; i < n; i++)
        if (list[i].a == a && list[i].b == b) return true;
    return false;
}

// Flood-fills the connected AIR region in-plane starting at (startA, startB).
// Fails (returns false) if the region grows past PORTAL_MAX_SPAN in either
// direction, which also caps the work done to a small, bounded amount.
static bool floodFillInterior(World* w, bool alongX, int c,
                               int startA, int startB,
                               PortalCell* cells, int* outCount,
                               int* minA, int* maxA, int* minB, int* maxB) {
    static const int DA[4] = {1, -1, 0, 0};
    static const int DB[4] = {0, 0, 1, -1};
    const int CAP = PORTAL_MAX_SPAN * PORTAL_MAX_SPAN;

    PortalCell stack[PORTAL_MAX_SPAN * PORTAL_MAX_SPAN];
    int sp = 0;
    int n = 0;

    stack[sp].a = (short)startA; stack[sp].b = (short)startB; sp++;
    *minA = *maxA = startA;
    *minB = *maxB = startB;

    while (sp > 0) {
        PortalCell c0 = stack[--sp];
        if (cellListHas(cells, n, c0.a, c0.b)) continue;
        if (blockAt(w, alongX, c0.a, c0.b, c) != BLOCK_AIR) continue;
        if (n >= CAP) return false;

        cells[n].a = c0.a; cells[n].b = c0.b; n++;
        if (c0.a < *minA) *minA = c0.a;
        if (c0.a > *maxA) *maxA = c0.a;
        if (c0.b < *minB) *minB = c0.b;
        if (c0.b > *maxB) *maxB = c0.b;
        if ((*maxA - *minA + 1) > PORTAL_MAX_SPAN) return false;
        if ((*maxB - *minB + 1) > PORTAL_MAX_SPAN) return false;

        for (int d = 0; d < 4; d++) {
            int na = c0.a + DA[d], nb = c0.b + DB[d];
            if (!cellListHas(cells, n, na, nb)) {
                if (sp >= CAP) return false;
                stack[sp].a = (short)na; stack[sp].b = (short)nb; sp++;
            }
        }
    }

    *outCount = n;
    return n > 0;
}

static bool tryLightAxis(World* w, bool alongX, int a0, int b0, int c0) {
    static const int DA[4] = {1, -1, 0, 0};
    static const int DB[4] = {0, 0, 1, -1};

    static PortalCell cells[PORTAL_MAX_SPAN * PORTAL_MAX_SPAN];

    for (int dir = 0; dir < 4; dir++) {
        int sa = a0 + DA[dir], sb = b0 + DB[dir];
        if (blockAt(w, alongX, sa, sb, c0) != BLOCK_AIR) continue;

        int minA, maxA, minB, maxB, n;
        if (!floodFillInterior(w, alongX, c0, sa, sb, cells, &n, &minA, &maxA, &minB, &maxB))
            continue;

        int width = maxA - minA + 1;
        int height = maxB - minB + 1;
        if (width < 2 || height < 3) continue;
        if ((long)width * (long)height != (long)n) continue; // not a filled rectangle

        bool ok = true;
        for (int a = minA - 1; a <= maxA + 1 && ok; a++) {
            for (int b = minB - 1; b <= maxB + 1 && ok; b++) {
                bool border = (a == minA - 1 || a == maxA + 1 || b == minB - 1 || b == maxB + 1);
                if (!border) continue;
                if (blockAt(w, alongX, a, b, c0) != BLOCK_OBSIDIAN) ok = false;
            }
        }
        if (!ok) continue;

        for (int i = 0; i < n; i++)
            setPortalAt(w, alongX, cells[i].a, cells[i].b, c0);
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
