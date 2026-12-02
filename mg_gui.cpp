// mg_gui.cpp
#include <windows.h>
#include <vulkan/vulkan.h>
#include "mg_gui.h"
#include "imgui.h"
#include "imgui_impl_win32.h"
#include "imgui_impl_vulkan.h"

extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam);

extern "C" {

// --- WIN32 ---
long long mg_gui_wndproc(void* hwnd, unsigned int msg, unsigned long long wParam, long long lParam) {
    return ImGui_ImplWin32_WndProcHandler((HWND)hwnd, (UINT)msg, (WPARAM)wParam, (LPARAM)lParam);
}

void mg_gui_init_win32(void* hwnd) {
    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGui::StyleColorsDark();
    ImGui_ImplWin32_Init((HWND)hwnd);
}

void mg_gui_shutdown_win32(void) {
    ImGui_ImplWin32_Shutdown();
    ImGui::DestroyContext();
}

// --- VULKAN ---
void mg_gui_init_vulkan(const mg_gui_vk_info* info) {
    ImGui_ImplVulkan_InitInfo init_info = {};
    init_info.Instance = info->instance;
    init_info.PhysicalDevice = info->physical_device;
    init_info.Device = info->device;
    init_info.QueueFamily = info->queue_family;
    init_info.Queue = info->queue;
    init_info.DescriptorPool = info->descriptor_pool;
    init_info.MinImageCount = info->image_count;
    init_info.ImageCount = info->image_count;

    // Nouvelle structure PipelineInfoMain (ImGui 1.91.9+)
    init_info.PipelineInfoMain.MSAASamples = VK_SAMPLE_COUNT_1_BIT;
    init_info.UseDynamicRendering = true;
    init_info.PipelineInfoMain.PipelineRenderingCreateInfo.sType = VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO_KHR;
    init_info.PipelineInfoMain.PipelineRenderingCreateInfo.colorAttachmentCount = 1;
    init_info.PipelineInfoMain.PipelineRenderingCreateInfo.pColorAttachmentFormats = &info->swapchain_format;

    ImGui_ImplVulkan_Init(&init_info);
}

void mg_gui_render(VkCommandBuffer cmd) {
    ImGui::Render();
    ImGui_ImplVulkan_RenderDrawData(ImGui::GetDrawData(), cmd);
}

void mg_gui_shutdown_vulkan(void) {
    ImGui_ImplVulkan_Shutdown();
}

// --- COMMUN ---
void mg_gui_new_frame(void) {
    ImGui_ImplVulkan_NewFrame();
    ImGui_ImplWin32_NewFrame();
    ImGui::NewFrame();
}

void mg_gui_draw_ui(void) {
    ImGui::ShowDemoWindow();
}

} // extern "C"