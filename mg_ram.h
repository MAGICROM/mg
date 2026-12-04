// mg_vram.h
#ifndef MG_VRAM_H
#define MG_VRAM_H

#include <stdint.h>
#include <stdbool.h>

#define TV_WIDTH  320
#define TV_HEIGHT 200

typedef struct {
    uint32_t pixels[TV_WIDTH * TV_HEIGHT]; // Format RGBA8 (0xAABBGGRR sur Little Endian)
    volatile bool dirty;                   // Passé à true par l'émulateur / IRQ quand l'écran change
} mg_tv_vram;

extern mg_tv_vram g_tv_vram;

#endif // MG_VRAM_H