#ifndef MG_GPU_HEAP_H
#define MG_GPU_HEAP_H

#include <vulkan/vulkan.h>
#include <stdint.h>
#include <stdbool.h>

typedef struct {
    VkDevice device;
    VkDeviceMemory memory;
    VkDeviceSize capacity;    // Taille totale allouée (ex: 64 Mo)
    VkDeviceSize offset;      // Curseur linéaire actuel
    uint8_t* mapped;          // Pointeur CPU persistant (NULL si DEVICE_LOCAL pur)
    uint32_t memoryTypeIndex;
} mg_gpu_heap;

// Macro utilitaire pour aligner n'importe quel offset sur une puissance de 2 (ex: 16, 64, 256)
#define MG_ALIGN_UP(val, align) (((val) + ((align) - 1)) & ~((align) - 1))

// Initialise un gros bloc mémoire GPU (mappé automatiquement si HOST_VISIBLE)
bool mg_heap_init(mg_gpu_heap* heap, VkPhysicalDevice physDev, VkDevice device,
                  VkDeviceSize size, VkMemoryPropertyFlags props);

// Alloue une tranche alignée dans le tas (retourne l'offset, ou UINT64_MAX si plein)
VkDeviceSize mg_heap_alloc_raw(mg_gpu_heap* heap, VkDeviceSize size, VkDeviceSize alignment);

// Crée et lie un VkBuffer directement dans le tas (et retourne son pointeur CPU si mappé)
bool mg_heap_create_buffer(mg_gpu_heap* heap, VkDeviceSize size, VkBufferUsageFlags usage,
                           VkBuffer* outBuffer, VkDeviceSize* outOffset, void** outMappedPtr);

// Lie une VkImage existante directement dans le tas
bool mg_heap_bind_image(mg_gpu_heap* heap, VkImage image, VkDeviceSize* outOffset);

// Remet le curseur à zéro (idéal pour un tas temporaire par frame)
static inline void mg_heap_reset(mg_gpu_heap* heap) { heap->offset = 0; }

// Libère le bloc mémoire GPU
void mg_heap_destroy(mg_gpu_heap* heap);

bool mg_heap_init_for_depth(mg_gpu_heap* heap, VkPhysicalDevice physDev, VkDevice device, VkDeviceSize size);
bool mg_heap_init_for_textures(mg_gpu_heap* heap, VkPhysicalDevice physDev, VkDevice device, VkDeviceSize size);


#endif // MG_GPU_HEAP_H

/* EXEMPLE D'UTILISATION
mg_heap_init(&v->vramHeap, v->carte_graphique, v->device,
             64 * 1024 * 1024, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
mg_heap_init(&v->uploadHeap, v->carte_graphique, v->device,
             16 * 1024 * 1024, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);

*/