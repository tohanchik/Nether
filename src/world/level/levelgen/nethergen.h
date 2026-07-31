#ifndef MCPSP_WORLD_LEVELGEN_NETHERGEN_H
#define MCPSP_WORLD_LEVELGEN_NETHERGEN_H

struct World;

// Fills the resident World buffer with Beta 1.7.3 nether terrain: the same
// terrainNoise1/2/3 density-field algorithm used by the overworld generator
// (ported from ChunkProviderHell173.generateBareTerrain), shaped by a second
// pair of noise fields (terrainNoise4/5, ported from the same class) that
// carve the nether's characteristic open caverns and low bedrock ceiling
// instead of falling off into open sky. A soul sand / gravel patch pass
// (ported from generateBiomeTerrain) runs on top, followed by the same
// worm-cave carver already used for the overworld. Reuses the same resident
// World buffer the overworld uses -- no extra memory required.
void worldGenerateNether(World* w, long seed, int genMask);

#endif
