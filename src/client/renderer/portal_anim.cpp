#include "client/renderer/portal_anim.h"
#include "gpu/texture.h"
#include "platform/time.h"
#include "world/level/levelgen/Random.h"
#include <pspkernel.h>
#include <cmath>

extern Texture g_terrain;
extern bool    g_haveTerrain;

// Procedural nether portal sprite, ported directly from the reference
// algorithm: two counter-spinning spirals (one offset toward the
// top-right) whose arms constrict with distance from center and whose
// intensity fades with distance, plus a small per-pixel random shimmer.
// `time` cycles 0..1 once per loop; a value of 1 reproduces the same
// image as 0 (aside from the random shimmer term).
static void setupPortalSprite(float time, unsigned int* out, int wide, int tall) {
    Random random(100);

    for (int x = 0; x < wide; x++) {
        for (int y = 0; y < tall; y++) {
            float n = 0.0f;

            for (int dir = 0; dir < 2; dir++) {
                // Both passes of this loop are done twice to create two
                // spirals, one of which is offset toward the top-right.
                float spiralX = (float)(x - dir * (wide / 2)) / (float)wide * 2.0f;
                float spiralY = (float)(y - dir * (tall / 2)) / (float)tall * 2.0f;

                if (spiralX < -1.0f)      spiralX += 2.0f;
                else if (spiralX >= 1.0f) spiralX -= 2.0f;
                if (spiralY < -1.0f)      spiralY += 2.0f;
                else if (spiralY >= 1.0f) spiralY -= 2.0f;

                float mag = spiralX * spiralX + spiralY * spiralY;
                float outSpiral = atan2f(spiralY, spiralX);

                // mag is used here to make the arms of the spiral constrict
                // the further from the centre of the spiral they are
                outSpiral += (time * (float)M_PI * 2.0f - (mag * 10.0f) + (float)(dir * 2)) *
                             (float)(dir * 2 - 1);

                // `(dir*2-1)` reverses the direction of the spiral if dir is
                // 0; `*0.5+0.5` brings it into the range 0..1 rather than
                // -1..1
                outSpiral = sinf(outSpiral) * 0.5f + 0.5f;

                // make the intensity of the spiral's arms diminish with
                // distance from the centre
                outSpiral /= (mag + 1.0f);

                // divide by two so the final range is 0..1 instead of 0..2,
                // as we're generating two spirals
                n += outSpiral / 2.0f;
            }

            n += random.nextFloat() * 0.1f; // shimmer the spirals slightly at random

            int r = (int)(n * n * 200.0f + 55.0f);
            int g = (int)(n * n * n * n * 255.0f);
            int b = (int)(n * 100.0f + 155.0f);
            if (r < 0) r = 0; else if (r > 255) r = 255;
            if (g < 0) g = 0; else if (g > 255) g = 255;
            if (b < 0) b = 0; else if (b > 255) b = 255;

            // ABGR order (matches water/lava composition elsewhere in this
            // file): blue doubles as the alpha channel, same as the
            // reference's `set_pixel(x, y, r, g, b, b)`.
            out[x + y * wide] = ((unsigned)b << 24) | ((unsigned)b << 16) | ((unsigned)g << 8) | (unsigned)r;
        }
    }
}

void animatePortalTexture() {
    static float timer = 0.0f;
    static float phase = 0.0f;

    float now = gameSeconds();
    if (now - timer < 0.05f) return;
    float dt = now - timer;
    timer = now;

    if (!g_haveTerrain) return;

    // One full loop through the shimmer cycle every ~3 seconds; wraps at 1
    // exactly like the reference (time=1 reproduces time=0 modulo shimmer).
    phase += dt / 3.0f;
    if (phase >= 1.0f) phase -= floorf(phase);

    unsigned int frame[16 * 16];
    setupPortalSprite(phase, frame, 16, 16);

    unsigned int* texPixels = (unsigned int*)g_terrain.data;
    int texW = g_terrain.texW;

    // Portal sprite lives at atlas cell (col=5, row=11) -- the second of the
    // two fully-unused cells reserved for nether content.
    for (int y = 0; y < 16; y++)
        for (int x = 0; x < 16; x++)
            texPixels[(11 * 16 + y) * texW + (5 * 16 + x)] = frame[x + y * 16];

    sceKernelDcacheWritebackInvalidateRange(&texPixels[(11 * 16) * texW + 5 * 16], 16 * texW * sizeof(unsigned int));
}
