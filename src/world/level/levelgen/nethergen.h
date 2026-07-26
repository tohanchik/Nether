#ifndef MCPSP_WORLD_LEVELGEN_NETHERGEN_H
#define MCPSP_WORLD_LEVELGEN_NETHERGEN_H

struct World;

// Allocates world arrays (like worldInitTerrain) and fills them with a Nether
// landscape: bedrock ceiling/floor, netherrack shell with open caverns, lava
// seas below the cavern floor and a scattering of glowstone. Reuses the same
// resident World buffer the overworld uses -- no extra memory required.
bool netherInitTerrain(World* w, long seed);

#endif
