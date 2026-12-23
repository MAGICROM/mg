// mg_gui.cpp
// mg_gui.cpp
#include <windows.h>
#include <vulkan/vulkan.h>
#include "mg_gui.h"
#include "mp_thread.h"
#include "imgui.h"
#include "imgui_impl_win32.h"
#include "imgui_impl_vulkan.h"
#include "mg_interface.h"
#include "mg_vulkan.h"

extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam);

static mp_mutex_t g_imgui_mtx;
static volatile bool g_imgui_initialized = false;
static volatile bool g_imgui_ready = false;

extern "C" {

// --- WIN32 (Thread Windows) ---
long long mg_gui_wndproc(void* hwnd, unsigned int msg, unsigned long long wParam, long long lParam) {
    if (!g_imgui_ready) return 0; // Ne rien faire tant que Vulkan n'a pas fini d'initialiser ImGui

    mp_mutex_lock(&g_imgui_mtx);
    LRESULT res = ImGui_ImplWin32_WndProcHandler((HWND)hwnd, (UINT)msg, (WPARAM)wParam, (LPARAM)lParam);
    mp_mutex_unlock(&g_imgui_mtx);
    return res;
}

void mg_gui_init_win32(void* hwnd) {
    if (!g_imgui_initialized) {
        mp_mutex_init(&g_imgui_mtx);
        g_imgui_initialized = true;
    }

    mp_mutex_lock(&g_imgui_mtx);
    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGui::StyleColorsDark();
    ImGui_ImplWin32_Init((HWND)hwnd);
    mp_mutex_unlock(&g_imgui_mtx);
}

void mg_gui_shutdown_win32(void) {
    if (!g_imgui_initialized) return;

    mp_mutex_lock(&g_imgui_mtx);
    g_imgui_ready = false;
    ImGui_ImplWin32_Shutdown();
    ImGui::DestroyContext();
    mp_mutex_unlock(&g_imgui_mtx);

    mp_mutex_destroy(&g_imgui_mtx);
    g_imgui_initialized = false;
}

// --- VULKAN (Thread TV) ---
void mg_gui_init_vulkan(const mg_gui_vk_info* info) {
    mp_mutex_lock(&g_imgui_mtx);

    ImGui_ImplVulkan_InitInfo init_info = {};
    init_info.Instance = info->instance;
    init_info.PhysicalDevice = info->physical_device;
    init_info.Device = info->device;
    init_info.QueueFamily = info->queue_family;
    init_info.Queue = info->queue;
    init_info.DescriptorPool = info->descriptor_pool;
    init_info.MinImageCount = info->image_count;
    init_info.ImageCount = info->image_count;

    init_info.PipelineInfoMain.MSAASamples = VK_SAMPLE_COUNT_1_BIT;
    init_info.UseDynamicRendering = true;
    init_info.PipelineInfoMain.PipelineRenderingCreateInfo.sType = VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO_KHR;
    init_info.PipelineInfoMain.PipelineRenderingCreateInfo.colorAttachmentCount = 1;
    init_info.PipelineInfoMain.PipelineRenderingCreateInfo.pColorAttachmentFormats = &info->swapchain_format;
    
    // Set depth attachment format to VK_FORMAT_D32_SFLOAT for depth testing
    init_info.PipelineInfoMain.PipelineRenderingCreateInfo.depthAttachmentFormat = VK_FORMAT_D32_SFLOAT;
    
    ImGui_ImplVulkan_Init(&init_info);
    g_imgui_ready = true; // Les 2 backends (Win32 + Vulkan) sont prêts !

    mp_mutex_unlock(&g_imgui_mtx);
}

void mg_gui_new_frame(void) {
    if (!g_imgui_ready) return;

    mp_mutex_lock(&g_imgui_mtx);
    ImGui_ImplVulkan_NewFrame();
    ImGui_ImplWin32_NewFrame();
    ImGui::NewFrame();
    mp_mutex_unlock(&g_imgui_mtx);
}


extern "C" {
bool mg_cant_compile(mg_vulkan* v);
void mg_trigger_shader_compile(mg_vulkan* v,uint32_t pslot);
bool mg_load_shader_source(const char* filepath, char* outBuffer, size_t bufferSize);
}
void mg_gui_draw_shader_editor(mg_vulkan* v) {
    ImGui::Begin("Fragment Shader");

    // Désactiver les boutons tant que l'ancien pipeline n'a pas fini sa retraite GPU
    bool canCompile = !mg_cant_compile(v);
    ImGui::BeginDisabled(!canCompile);

    // Bouton 1 : Relit le fichier sur le disque et compile
    if (ImGui::Button("Recharger depuis fichier")) {
        if (mg_load_shader_source("shaders/tv.frag", v->liveFragSource,sizeof(v->liveFragSource))) {
            mg_trigger_shader_compile(v,0);
        }
    }

    ImGui::SameLine();

    // Bouton 2 : Compile le texte actuel de l'éditeur (ou Ctrl+Entrée)
    bool ctrlEnter = ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows) &&
                     ImGui::GetIO().KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_Enter);

    if (ImGui::Button("Compiler (Ctrl+Entree)") || ctrlEnter) {
        mg_trigger_shader_compile(v,0);
    }

    ImGui::EndDisabled();

    // Zone d'édition en RAM
    ImGui::InputTextMultiline(
        "##glsl",
        v->liveFragSource,
        sizeof(v->liveFragSource),
        ImVec2(-FLT_MIN, ImGui::GetTextLineHeight() * 20),
        ImGuiInputTextFlags_AllowTabInput
    );

    // Affichage des erreurs shaderc si le GLSL est invalide
    if (v->liveShaderError[0] != '\0') {
        ImGui::Separator();
        ImGui::TextColored(ImVec4(1.0f, 0.35f, 0.35f, 1.0f), "%s", v->liveShaderError);
    }

    ImGui::End();
}

// Variables statiques (ou stockées directement dans ta structure sn_Interface / mg_vulkan)
float s_sunAzimuth    = 0.6f;  // Rotation horizontale (radians)
float s_sunElevation  = 0.85f; // Hauteur du soleil (radians)
float s_biasConstant  = 1.25f;
float s_biasSlope     = 1.75f;
float s_shaderBias    = 0.00005f;

void mg_gui_draw_ui2(void) {// À placer juste avant mp_mutex_unlock(&g_imgui_mtx); dans mg_gui_draw_ui() :
    if (ImGui::Begin("Éclairage & Ombres")) {
    
    ImGui::Text("Direction du Soleil");
    ImGui::SliderAngle("Azimut", &s_sunAzimuth, -180.0f, 180.0f);
    ImGui::SliderAngle("Élévation", &s_sunElevation, -80.0, 80.0f);

    
    //ImGui::Text("Vecteur Unité : (%.3f, %.3f, %.3f)", sunDir[0], sunDir[1], sunDir[2]);

    ImGui::Separator();
    ImGui::Text("Shadow Map Bias");
    ImGui::SliderFloat("Depth Bias Constant", &s_biasConstant, 0.0f, 5.0f, "%.2f");
    ImGui::SliderFloat("Depth Bias Slope", &s_biasSlope, 0.0f, 5.0f, "%.2f");
    ImGui::SliderFloat("Shader Bias (PCF)", &s_shaderBias, 0.0f, 0.002f, "%.6f");

    if (ImGui::Button("Réinitialiser Bias")) {
        s_biasConstant = 1.25f;
        s_biasSlope    = 1.75f;
        s_shaderBias   = 0.00005f;
    }

    ImGui::End();
    }
}

void mg_gui_draw_ui(void) {
    if (!g_imgui_ready) return;

    mp_mutex_lock(&g_imgui_mtx);
    sn_Interface* ifc = mg_get();

    if (ImGui::Begin("Moniteur Entrées & Horloge")) {
      double t = ifc->level_time;
        int total_seconds = (int)t;
        int minutes = total_seconds / 60;
        int seconds = total_seconds % 60;
        int millis  = (int)((t - total_seconds) * 1000.0);

        ImGui::Text("FPS : %.1f (dt: %.3f ms) (level time: %02d:%02d.%03d)",
            ifc->fps,
            ifc->delta_time * 1000.0,
            minutes,
            seconds,
            millis
        );

        ImGui::Separator();
        ImGui::Text("Souris HID Delta : (%ld, %ld)", ifc->mdX, ifc->mdY);
        ImGui::Text("Souris Rad       : (%.5f, %.5f)", ifc->wfX, ifc->wfY);
        ImGui::Text("Window Size      : (%ld, %ld)", ifc->destWidth, ifc->destHeight);
        ImGui::Text("Molette          : %d (Zoom: %.2f)", ifc->wheelDelta, ifc->base);
        ImGui::Text("Boutons Souris   : G:%d  D:%d  M:%d",
            ifc->MouseBt[0].pressed, ifc->MouseBt[1].pressed, ifc->MouseBt[2].pressed);

        ImGui::Separator();
        ImGui::Text("Touches actives (MakeCode) :");
        for (int i = 0; i < 256; i++) {
            if (ifc->Keys[i].pressed) {
                ImGui::SameLine();
                ImGui::Text("[0x%02X]", i);
            }
        }
    }
    ImGui::End();
    ImGui::ShowDemoWindow();
    mp_mutex_unlock(&g_imgui_mtx);
}

void mg_gui_render(VkCommandBuffer cmd) {
    if (!g_imgui_ready) return;

    mp_mutex_lock(&g_imgui_mtx);
    ImGui::Render();
    ImGui_ImplVulkan_RenderDrawData(ImGui::GetDrawData(), cmd);
    mp_mutex_unlock(&g_imgui_mtx);
}

void mg_gui_shutdown_vulkan(void) {
    if (!g_imgui_initialized) return;

    mp_mutex_lock(&g_imgui_mtx);
    g_imgui_ready = false;
    ImGui_ImplVulkan_Shutdown();
    mp_mutex_unlock(&g_imgui_mtx);
}

} // extern "C"
