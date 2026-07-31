#ifndef MCPSP_WORLD_LEVEL_DIMENSION_TRAVEL_H
#define MCPSP_WORLD_LEVEL_DIMENSION_TRAVEL_H

struct World;

// Set (game thread, e.g. from NetherPortalTile::entityInside) when a portal has
// finished its contact-time countdown. Consumed once by gameRender()'s own
// stage machine (mirroring how initial world gen/load already works), which
// runs performDimensionTravel() on a worker thread with a loading screen.
extern volatile bool g_dimensionTravelRequested;
extern volatile int  g_dimensionTravelTarget;

void requestDimensionTravel(int targetDim);

// Saves the currently-resident dimension to its own save folder, frees the
// World buffer, loads-or-generates the target dimension into the very same
// buffer (no extra memory used), and drops the player at a linked portal
// (building one nearby if none exists yet). Safe to call from a worker thread.
// Returns false only on allocation failure.
bool performDimensionTravel(World* w, int targetDim);

// Convenience helpers for code that only cares about "which dimension is the
// player in / what's the other one", without needing to reach into World
// directly -- mainly used by NetherPortalTile, which only sees a World*.
int activeDimension();
int otherDimension(int dim);

#endif
