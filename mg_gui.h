// mg_gui.h
#ifndef MG_GUI_H
#define MG_GUI_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// --- CÔTÉ FENÊTRE (mg_window.c) ---
// On passe void* pour éviter d'exposer windows.h partout si besoin
long long mg_gui_wndproc(void* hwnd, unsigned int msg, unsigned long long wParam, long long lParam);
void mg_gui_init_win32(void* hwnd);
void mg_gui_shutdown_win32(void);

// --- CÔTÉ VULKAN (mg_vulkan.c) ---
// Types opaques ou inclus uniquement si VK_VERSION_1_0 est défini
#ifdef VK_VERSION_1_0
typedef struct {
    VkInstance instance;
    VkPhysicalDevice physical_device;
    VkDevice device;
    uint32_t queue_family;
    VkQueue queue;
    VkDescriptorPool descriptor_pool;
    VkFormat swapchain_format;
    uint32_t image_count;
} mg_gui_vk_info;

void mg_gui_init_vulkan(const mg_gui_vk_info* info);
void mg_gui_render(VkCommandBuffer cmd);
void mg_gui_shutdown_vulkan(void);
#endif

// --- COMMUN (main.c ou boucle principale) ---
void mg_gui_new_frame(void);
void mg_gui_draw_ui(void);
void mg_gui_draw_ui2(void);

#ifdef __cplusplus
}
#endif

#endif // MG_GUI_H
