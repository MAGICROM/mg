#pragma once
#include <stdbool.h>
#include <stdint.h>

#define MMIO_PAGE_SHIFT 12                      // Pages de 4096 octets (2^12)
#define MMIO_PAGE_SIZE  (1ULL << MMIO_PAGE_SHIFT)
#define MMIO_MAX_PAGES  65536                   // Couvre jusqu'à 256 Mo d'espace adressable direct

typedef struct MMIO_DEVICE {
    const char *name;
    uint64_t start_addr;
    uint64_t end_addr;
    void *ctx;
    uint64_t (*read)(void *ctx, uint64_t offset, uint8_t size);
    void     (*write)(void *ctx, uint64_t offset, uint64_t val, uint8_t size);
} MMIO_DEVICE;

typedef struct {
    // Table de correspondance rapide : 1 pointeur par page de 4 Ko (NULL = RAM pure)
    MMIO_DEVICE *page_map[MMIO_MAX_PAGES];
} MMIO_BUS;

// Enregistrer un périphérique sur une plage d'adresses
static inline bool mmio_register(MMIO_BUS *bus, MMIO_DEVICE *dev) {
    uint64_t start_page = dev->start_addr >> MMIO_PAGE_SHIFT;
    uint64_t end_page   = dev->end_addr   >> MMIO_PAGE_SHIFT;

    if (end_page >= MMIO_MAX_PAGES) return false;

    for (uint64_t p = start_page; p <= end_page; p++) {
        bus->page_map[p] = dev;
    }
    return true;
}

// Lookup ultra-rapide en O(1) pour vm_read et vm_write
static inline MMIO_DEVICE *mmio_lookup(const MMIO_BUS *bus, uint64_t addr) {
    uint64_t page = addr >> MMIO_PAGE_SHIFT;
    if (page >= MMIO_MAX_PAGES) return NULL;

    MMIO_DEVICE *dev = bus->page_map[page];
    // Vérifie que l'adresse tombe exactement dans la sous-plage du périphérique au sein de la page
    if (dev && addr >= dev->start_addr && addr <= dev->end_addr) {
        return dev;
    }
    return NULL;
}
