#include "mg_utils.h"
#include "mg_gui.h"
#include <stdbool.h>
#include <stdint.h>
#include <windows.h>
#include <process.h> // Pour _beginthreadex
#include <hidusage.h> // Human Interface Device (Hi du Sage)
#include <math.h>
#define SN_INTERFACE_H_IMPL_WIN32_SINGLETON
#include "mg_interface.h"
// Drapeau partagé pour arrêter proprement tous les threads à la fermeture
volatile bool g_system_running = true;


typedef struct {
    uint8_t id;
    HWND hwnd;
    uint32_t width, height;
    int32_t x_win_mouse, y_win_mouse;
    bool resizing;
    volatile bool running; // Partagé avec le thread de rendu
} WINDOW;

VEC_DEF(WINDOW, Windows);
Windows winds = {0};

WINDOW* has_hwnd(HWND hwnd) {
    for (size_t i = 0; i < winds.count; i++) {
        if (winds.data[i].hwnd == hwnd) return &winds.data[i];
    }
    return NULL;
}

HWND mg_hwnd(uint8_t id) {
    if (id >= winds.count) return NULL;
    return winds.data[id].hwnd;
}

RAWINPUT lpb[2];

// --- CALLBACK DE LA FENÊTRE ---
LRESULT CALLBACK WndProc(HWND hWnd, UINT uMsg, WPARAM wParam, LPARAM lParam) {
    // 1. Laisser ImGui intercepter la souris/clavier en priorité
    if (mg_gui_wndproc(hWnd, uMsg, wParam, lParam)) {
        return 1;
    }

    WINDOW* window = has_hwnd(hWnd);
    if (!window) {
        return DefWindowProc(hWnd, uMsg, wParam, lParam);
    }

    switch (uMsg) {
    case WM_CLOSE:
        g_system_running = false;
        window->running = false; // Signale au thread Vulkan de s'arrêter
        Sleep(20);
        DestroyWindow(hWnd);
        break;

    case WM_INPUT:
		{ 
		UINT dwSize;
		GetRawInputData((HRAWINPUT)lParam, RID_INPUT, NULL, &dwSize, sizeof(RAWINPUTHEADER));
		
		if (GetRawInputData((HRAWINPUT)lParam, RID_INPUT, lpb, &dwSize, sizeof(RAWINPUTHEADER)) != dwSize)
			OutputDebugString (TEXT("GetRawInputData does not return correct size !\n")); 

		RAWINPUT* raw = (RAWINPUT*)lpb;

		if (raw->header.dwType == RIM_TYPEKEYBOARD)mg_key(raw);
		else if (raw->header.dwType == RIM_TYPEMOUSE)mg_mouse(raw);  
		}
		break;
		
	case WM_DESTROY:
        PostQuitMessage(0);
        break;

    case WM_SIZE:
        if (wParam != SIZE_MINIMIZED) {
            window->width = LOWORD(lParam);
            window->height = HIWORD(lParam);
            sn_interface_size(LOWORD(lParam),HIWORD(lParam));
        }
        break;

    case WM_GETMINMAXINFO: {
        LPMINMAXINFO minMaxInfo = (LPMINMAXINFO)lParam;
        minMaxInfo->ptMinTrackSize.x = 320;
        minMaxInfo->ptMinTrackSize.y = 240;
        break;
    }

    case WM_ENTERSIZEMOVE:
        window->resizing = true;
        break;

    case WM_EXITSIZEMOVE:
        window->resizing = false;
        break;

    case WM_MOUSEMOVE:
        window->x_win_mouse = (int32_t)LOWORD(lParam) - (int32_t)(window->width / 2);
        window->y_win_mouse = (int32_t)HIWORD(lParam) - (int32_t)(window->height / 2);
        sn_interface_winmouse(LOWORD(lParam),HIWORD(lParam));
        break;
    }

    return DefWindowProc(hWnd, uMsg, wParam, lParam);
}

// --- CRÉATION DE LA FENÊTRE ---
uint8_t mg_create_window(const char* title, uint32_t width, uint32_t height) {
    HINSTANCE hInstance = GetModuleHandle(NULL);
    const char* className = "SEPA_WindowClass";

    // Enregistrement de la classe (une seule fois)
    static bool classRegistered = false;
    if (!classRegistered) {
        WNDCLASSEXA wc = {
            .cbSize = sizeof(WNDCLASSEXA),
            .style = CS_HREDRAW | CS_VREDRAW | CS_OWNDC,
            .lpfnWndProc = WndProc,
            .hInstance = hInstance,
            .hCursor = LoadCursor(NULL, IDC_ARROW),
            .lpszClassName = className
        };
        RegisterClassExA(&wc);
        classRegistered = true;
    }

    // Calcul de la taille exacte avec les bordures Windows
    RECT rect = { 0, 0, (LONG)width, (LONG)height };
    AdjustWindowRect(&rect, WS_OVERLAPPEDWINDOW, FALSE);
    sn_interface_size(width,height);

    uint8_t id = (uint8_t)winds.count;
    vec_push(&winds, ((WINDOW){
        .id = id,
        .width = width,
        .height = height,
        .running = true
    }));

    HWND hwnd = CreateWindowExA(
        0,
        className,
        title,
        WS_OVERLAPPEDWINDOW | WS_VISIBLE,
        CW_USEDEFAULT, CW_USEDEFAULT,
        rect.right - rect.left,
        rect.bottom - rect.top,
        NULL, NULL, hInstance, NULL
    );

    winds.data[id].hwnd = hwnd;

    // Initialisation du contexte ImGui Win32 pour cette fenêtre
    mg_gui_init_win32(hwnd);

	RAWINPUTDEVICE Rid[2];
        
	Rid[0].usUsagePage = 0x01;          // HID_USAGE_PAGE_GENERIC
	Rid[0].usUsage = 0x02;              // HID_USAGE_GENERIC_MOUSE
	Rid[0].dwFlags = 0; //RIDEV_NOLEGACY;    // adds mouse and also ignores legacy mouse messages
	Rid[0].hwndTarget = hwnd;

	Rid[1].usUsagePage = 0x01;          // HID_USAGE_PAGE_GENERIC
	Rid[1].usUsage = 0x06;              // HID_USAGE_GENERIC_KEYBOARD
	Rid[1].dwFlags = 0; //RIDEV_NOLEGACY;    // adds keyboard and also ignores legacy keyboard messages
	Rid[1].hwndTarget = hwnd;

	if (RegisterRawInputDevices(Rid, 2, sizeof(Rid[0])) == FALSE)
	{
		
	}

    return id;
}

// --- BOUCLE DE MESSAGES WIN32 (Thread Principal) ---
void mg_window_loop(void) {
	
    MSG msg;
    // GetMessage dort tant qu'il n'y a pas d'événement (0% CPU sur ce thread)
    while (GetMessage(&msg, NULL, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessage(&msg);
    }
}

// Variable globale ou struct partagée pour arrêter le thread proprement
static volatile bool g_render_running = true;

#include "mg_vulkan.h"
void mg_vulkan_attach_win32(HWND hwnd);
// --- THREAD DE RENDU VULKAN ---
unsigned __stdcall vulkan_render_thread(void* arg) {
    HWND hwnd = (HWND)arg;
    WINDOW *win = has_hwnd(hwnd);
    // 1. Initialisation de Vulkan (Instance, Surface Win32, Device, Swapchain, ImGui Vulkan)
    mg_vulkan_open();
	mg_vulkan_attach_win32(hwnd);
    mg_vulkan_startup(win->width,win->height);
    
    // 2. Boucle de rendu continue (tourne même pendant le redimensionnement de fenêtre !)
    while (g_render_running) {
        mg_vulkan_next_frame(win->width, win->height);
    }

    // 3. Nettoyage Vulkan (vkDeviceWaitIdle puis destruction)
    mg_vulkan_close();
    return 0;
}
int end_audio();
// --- THREAD DE FENETRE WINDOWS ---
unsigned __stdcall windows_msg_loop(void* arg) {
	// 1. Créer la fenêtre sur le thread principal (obligatoire sous Win32)
    uint8_t win_id = mg_create_window("SEPA - Désassembleur 6502 / x86", 1280, 720);
    HWND hwnd = mg_hwnd(win_id);

    // 2. Démarrer le thread Vulkan en lui passant le HWND
    HANDLE hRenderThread = (HANDLE)_beginthreadex(NULL, 0, vulkan_render_thread, hwnd, 0, NULL);

    // 3. Lancer la boucle d'événements Windows (bloque jusqu'à la fermeture de la fenêtre)
    mg_window_loop();
    end_audio();
    // 4. La fenêtre est fermée : arrêter proprement le thread Vulkan et attendre sa fin
    g_render_running = false;
    WaitForSingleObject(hRenderThread, INFINITE);
    CloseHandle(hRenderThread);

    return 0;
}


// ============================================================================
// THREAD 3 : TV / GPU (VULKAN)
// ============================================================================
unsigned __stdcall tv_vulkan_thread(void* arg) {
    HWND hwnd = (HWND)arg;
    WINDOW* win = has_hwnd(hwnd);

    mg_vulkan_open();
    mg_vulkan_attach_win32(hwnd);
    mg_vulkan_startup(win->width, win->height);

    // Boucle de balayage TV (rafraîchit la VRAM tant que le système tourne)
    while (g_system_running) {
        mg_vulkan_next_frame(win->width, win->height);
    }

    mg_vulkan_ending();
    mg_vulkan_close();
    return 0;
}

// ============================================================================
// THREAD 2 : CPU ÉMULATEUR + DÉSASSEMBLEUR + IRQ
// ============================================================================
void mg_ex_main(void);

unsigned __stdcall emulator_cpu_thread(void* arg) {
    mg_ex_main();
}

// ============================================================================
// THREAD 1 (PRINCIPAL) : FENÊTRE WINDOWS & ENTRÉES CLAVIER/SOURIS
// ============================================================================

void mg_test_vulkan(void) {
    
    HANDLE hOut = GetStdHandle(STD_OUTPUT_HANDLE);
    if (hOut == INVALID_HANDLE_VALUE) return;

    DWORD dwMode = 0;
    if (!GetConsoleMode(hOut, &dwMode)) return;

    dwMode |= ENABLE_VIRTUAL_TERMINAL_PROCESSING;
    SetConsoleMode(hOut, dwMode);
    
    int row, col, n;
    
    for (row = 0; row < 11; row++) {
        for (col = 0; col < 10; col++) {
            n = 10 * row + col;
            if (n > 109) break;
            printf("\x1b[%dm %3d\x1b[m", n, n);
        }
        printf("\n");
    }   
   
    // 1. Créer la fenêtre Windows sur le thread principal
    uint8_t win_id = mg_create_window("SEPA - TV & Desassembleur", 1280, 720);
    HWND hwnd = mg_hwnd(win_id);

    // 2. Lancer le Thread TV (Vulkan)
    HANDLE hTvThread = (HANDLE)_beginthreadex(NULL, 0, tv_vulkan_thread, hwnd, 0, NULL);

    // 3. Lancer le Thread Émulateur (CPU + Désassembleur)
    HANDLE hEmuThread = (HANDLE)_beginthreadex(NULL, 0, emulator_cpu_thread, NULL, 0, NULL);

    // 4. Boucle d'événements Windows (tourne jusqu'à ce que tu fermes la fenêtre)
    mg_window_loop();

    // 5. Fermeture propre : on signale l'arrêt aux deux autres threads et on les attend
    g_system_running = false;
    WaitForSingleObject(hEmuThread, INFINITE);
    WaitForSingleObject(hTvThread, INFINITE);

    CloseHandle(hEmuThread);
    CloseHandle(hTvThread);
}



