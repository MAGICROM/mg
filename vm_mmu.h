#pragma once
#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#define PAGE_SHIFT 12ULL
#define PAGE_SIZE  (1ULL << PAGE_SHIFT) // 4096 octets
#define PAGE_MASK  (PAGE_SIZE - 1)

#define TLB_SIZE   64                    // Puissance de 2 (cache rapide L1)
#define TLB_MASK   (TLB_SIZE - 1)
#define HASH_BUCKETS 1024                // Table de hachage des pages allouées

typedef struct PAGE_ENTRY {
    uint64_t vpn;                        // Virtual Page Number (addr >> 12)
    uint8_t *host_mem;                   // Pointeur vers les 4096 octets alloués sur l'hôte
    struct PAGE_ENTRY *next;
} PAGE_ENTRY;

typedef struct {
    // Cache TLB à accès direct (O(1) sans boucle dans 99 % des accès)
    struct {
        uint64_t vpn;
        uint8_t *host_mem;
    } tlb[TLB_SIZE];

    PAGE_ENTRY *buckets[HASH_BUCKETS];
    size_t allocated_pages;
    size_t max_pages;                    // Plafond de sécurité (ex: 16384 pages = 64 Mo max)
} SOFT_MMU;
