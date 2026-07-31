#include "world/level/dimension_travel.h"
#include "world/level/world.h"
#include "world/level/level.h"
#include "world/level/storage/level_storage.h"
#include "world/level/storage/worldlist.h"
#include "world/level/tile/nether_portal.h"
#include "client/player/player_state.h"
#include "world/entity/local_player.h"
#include "world/entity/player.h"

#include <string.h>
#include <stdio.h>
#include <pspiofilemgr.h>

volatile bool g_dimensionTravelRequested = false;
volatile int  g_dimensionTravelTarget = DIM_OVERWORLD;

void requestDimensionTravel(int targetDim) {
    if (g_dimensionTravelRequested) return; // one at a time
    g_dimensionTravelTarget = targetDim;
    g_dimensionTravelRequested = true;
}

int activeDimension() { return g_level.w ? g_level.w->dimension : DIM_OVERWORLD; }
int otherDimension(int dim) { return (dim == DIM_NETHER) ? DIM_OVERWORLD : DIM_NETHER; }

// Remembers the overworld's save directory across trips into the Nether, so a
// round trip always comes back to the same folder regardless of which
// dimension happens to be "active" at the moment (see below).
static char s_baseWorldDir[320] = {0};

static void netherDirFor(const char* baseDir, char* out, int outCap) {
    snprintf(out, outCap, "%s/DIM-1", baseDir);
}

bool performDimensionTravel(World* w, int targetDim) {
    int sourceDim = w->dimension;

    const char* activeDir = LevelStorage::getActiveDir();
    long seed = LevelStorage::getActiveSeed();
    int gameType = LevelStorage::getActiveGameType();
    int genMask = LevelStorage::getActiveGenMask();
    char name[64];
    strncpy(name, LevelStorage::getActiveName(), sizeof(name) - 1);
    name[sizeof(name) - 1] = '\0';

    if (sourceDim == DIM_OVERWORLD) {
        strncpy(s_baseWorldDir, activeDir, sizeof(s_baseWorldDir) - 1);
        s_baseWorldDir[sizeof(s_baseWorldDir) - 1] = '\0';
    }

    char srcDir[320];
    strncpy(srcDir, activeDir, sizeof(srcDir) - 1);
    srcDir[sizeof(srcDir) - 1] = '\0';

    // Where the player currently stands is also where we compute the linked
    // destination coordinates from (classic 1:8 overworld<->nether scale).
    float px = g_level.player ? g_level.player->x : WORLD_W / 2.0f;
    float pz = g_level.player ? g_level.player->z : WORLD_D / 2.0f;
    float py = g_level.player ? g_level.player->y : 70.0f;

    int destX, destZ;
    if (targetDim == DIM_NETHER) {
        destX = (int)(px / 8.0f);
        destZ = (int)(pz / 8.0f);
    } else {
        destX = (int)(px * 8.0f);
        destZ = (int)(pz * 8.0f);
    }
    const int MARGIN = 16;
    if (destX < MARGIN) destX = MARGIN;
    if (destZ < MARGIN) destZ = MARGIN;
    if (destX > WORLD_W - MARGIN) destX = WORLD_W - MARGIN;
    if (destZ > WORLD_D - MARGIN) destZ = WORLD_D - MARGIN;

    // 1. Save whatever dimension is currently resident.
    LevelStorage::save(w, srcDir, seed, gameType, name, true);

    // 2. Free it and figure out where the target dimension lives on disk.
    worldFree(w);

    char dstDir[320];
    if (targetDim == DIM_NETHER) {
        netherDirFor(s_baseWorldDir, dstDir, sizeof(dstDir));
        sceIoMkdir(dstDir, 0777);
    } else {
        strncpy(dstDir, s_baseWorldDir, sizeof(dstDir) - 1);
        dstDir[sizeof(dstDir) - 1] = '\0';
    }

    // 3. Load it if it already exists, otherwise generate it fresh. A saved
    // nether folder is loaded even if the world type on record isn't
    // WORLD_TYPE_NETHER (older saves, or a world that started as flat) --
    // once a dimension has terrain on disk, that terrain is authoritative
    // over what a fresh generation would produce.
    bool ok;
    if (LevelStorage::hasSave(dstDir)) {
        long s2; int gt2;
        ok = LevelStorage::load(w, dstDir, &s2, &gt2);
    } else if (targetDim == DIM_NETHER) {
        ok = worldInitTerrain(w, seed, WORLD_TYPE_NETHER);
    } else {
        ok = worldInitTerrain(w, seed, WORLD_TYPE_OLD);
    }
    if (!ok) return false;
    w->dimension = targetDim;

    LevelStorage::setActiveWorld(dstDir, seed, gameType, name,
                                 targetDim == DIM_NETHER ? WORLD_TYPE_NETHER : WORLD_TYPE_OLD,
                                 genMask);
    worldListTouch(dstDir);

    // 4. Find (or build) the portal the player should arrive at.
    int portX, portY, portZ;
    int defaultY = (int)py;
    if (defaultY < 8) defaultY = 8;
    if (defaultY > WORLD_H - 12) defaultY = WORLD_H - 12;

    bool found = findNearestPortal(w, destX, defaultY, destZ, 128, &portX, &portY, &portZ);
    if (!found) found = buildPortalNear(w, destX, defaultY, destZ, &portX, &portY, &portZ);

    if (found && g_level.player) {
        g_level.player->x = portX + 0.5f;
        g_level.player->z = portZ + 0.5f;
        g_level.player->y = portY + PLAYER_EYE;
        g_level.player->portalCooldownTicks = 100;
        g_level.player->inPortalTicks = 0;
    }

    return true;
}
