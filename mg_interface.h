#ifndef SN_INTERFACE_H
#define SN_INTERFACE_H 2026 //3 Decembre

enum soundmessage
{
	msg_stop = 0, //quit driver
	msg_play, //joue un son	 ptr = uint32_t*
	msg_music //lis une musique ptr =  char*
};

#define DELAY_FAST 0.15f

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct OndeMsg
{
	int port;
	int msg;
	void* ptr;
}OndeMsg;
//Chaque touche et bouton
typedef struct sn_Key
{
	bool pressed;
	bool fastclick;
	long long timestamp;
	float duration;
}sn_Key;

typedef struct sn_Interface
{	
	bool _no_initialized; //For initialisation
	long long c_start;	//Actual high precision time
	double level_time;
	double delta_time;	//temps lissé par intégration
	double fps;			
	
	uint32_t count_msg;
	OndeMsg message[16];
	sn_Key Keys[256];
	sn_Key MouseBt[5];
	short wheelDelta;
	long wX; 		//Window
	long wY;
	
	long mdX; 		//Delta de HID
	long mdY;

	long mX; 		//Delta de HID ou Position de HID
	long mY;

	float delta_smoothX; 	//Delta de la souris smooth
	float delta_smoothY;
	
	float delta_directX; 	//Delta discret direct
	float delta_directY;

	float wfX; 		//Window -1 1 et aspect ration
	float wfY;

	float aspectH; 		//Window -1 1 et aspect ration
	float aspectV;
	float base;
	float baseexp;
	
	float aspectratio;
	unsigned short destWidth;
	unsigned short destHeight;
	
	bool resizing;
	void (*callbackdown_fn)(void *arg);
	void (*callbackup_fn)(void *arg);
}sn_Interface;

sn_Interface *mg_tick(void);
sn_Interface *mg_get(void);
void PostMsg(int port, int msg, void* ptr);
OndeMsg *GetMsg(unsigned long *pcount_msg, OndeMsg *pmessage);
void sn_interface_size(unsigned short Width,unsigned short Height);
void sn_interface_winmouse(unsigned short X,unsigned short Y);

#ifdef SN_INTERFACE_H_IMPL_WIN32_SINGLETON
static sn_Interface sn_interface;
sn_Interface *mg_get(void){
	return &sn_interface;
};
#ifdef _WIN32
    #define WIN32_LEAN_AND_MEAN
    #include <windows.h>
#endif
bool input_pressed(sn_Key* k,long time)
	{																				
	if(k->duration < DELAY_FAST)
		k->fastclick = true;
	if(!k->pressed)
		{
		k->duration = 0.f;
		k->pressed = true;
		}
	k->timestamp = time;
	}

bool input_released(sn_Key* k,long time)
	{																				
	if(k->duration < DELAY_FAST && k->fastclick)
		{
		k->fastclick = false;	//double click
		k->pressed = false;
		return true;
		}
	k->fastclick = false;
	k->pressed = false;
	return false;
	}

#define MOUSE_INPUT(x, maskpressed, maskreleased) \
	if(raw->data.mouse.usButtonFlags & maskpressed)input_pressed(&sn_interface.MouseBt[x],sn_interface.c_start); \
	if(raw->data.mouse.usButtonFlags & maskreleased)input_released(&sn_interface.MouseBt[x],sn_interface.c_start); 	
    



void PostMsg(int port, int msg, void* ptr)
{
	sn_interface.message[sn_interface.count_msg].port = port;
	sn_interface.message[sn_interface.count_msg].msg = msg;
	sn_interface.message[sn_interface.count_msg++].ptr = ptr;
	if(sn_interface.count_msg > 15)sn_interface.count_msg = 0;
}

OndeMsg * GetMsg(unsigned long *pcount_msg, OndeMsg *pmessage)
{
	if(*pcount_msg == sn_interface.count_msg)return 0;
	(*pmessage) = sn_interface.message[(*pcount_msg)++];
	if((*pcount_msg)> 15)(*pcount_msg) = 0;
	return pmessage;
}

void sn_interface_winmouse(unsigned short X,unsigned short Y){
    if (sn_interface.destWidth == 0 || sn_interface.destHeight == 0) return;
	sn_interface.wX = X;
	sn_interface.wY = Y;

    // 1. Coordonnées normalisées NDC [-1.0, +1.0] (0,0 au centre de la fenêtre)
    float ndcX = ((float)sn_interface.wX / (float)sn_interface.destWidth) * 2.0f - 1.0f;
    float ndcY = ((float)sn_interface.wY / (float)sn_interface.destHeight) * 2.0f - 1.0f; // Mettre un "-" devant si +1 doit être en haut

    // 2. Application de l'aspect ratio pour que X et Y soient isométriques (pas d'étirement)
    sn_interface.wfX = ndcX * sn_interface.aspectratio;
    sn_interface.wfY = ndcY;
}

void sn_interface_size(unsigned short Width,unsigned short Height){

	sn_Interface* ifc = mg_get();
    ifc->destWidth = Width;
	ifc->destHeight = Height;
	ifc->aspectratio = (float)ifc->destWidth/(float)ifc->destHeight;
	ifc->aspectH = ifc->base / ifc->destWidth; 		
	ifc->aspectV = ifc->base / ifc->destHeight;
    ifc->resizing = false; 
}

inline static long long sn_interface_tick(sn_Interface* ifc){

    static LARGE_INTEGER Frequency;
	static LARGE_INTEGER time_start;
	static LARGE_INTEGER time_now;
	static int pos = 0;
	static double fpss[128];

	if(!ifc->_no_initialized)
		{
			QueryPerformanceFrequency(&Frequency); 
			QueryPerformanceCounter(&time_start);
			ifc->_no_initialized = true; 
		}
	
	//Update time
	QueryPerformanceCounter(&time_now); 
	time_now.QuadPart -= time_start.QuadPart;
	time_now.QuadPart *= 1000000;
	time_now.QuadPart /= Frequency.QuadPart;

	long long Tick = time_now.QuadPart - ifc->c_start;
	ifc->c_start = time_now.QuadPart;

	//Converti les clock processeur en millisecond et stocke les 128 derniers
	fpss[pos] = (double)Tick;
	fpss[pos] *= 0.000001;
	pos++;
	if(pos>127)pos=0;
	
	//Fais une integrale et calcule un delta moyen et les fps
	ifc->fps = 0.0f;
	for(volatile int i = 0; i < 128; i++)ifc->fps += fpss[i];
	ifc->fps /= 128.0;
	float dt = ifc->delta_time = ifc->fps;
	ifc->level_time += ifc->delta_time;
	ifc->fps = (ifc->delta_time > 0.0) ? (1.0 / ifc->delta_time) : 0.0;

	sn_interface.delta_smoothX = sn_interface.delta_directX * 0.28f * dt; 
	sn_interface.delta_smoothY = sn_interface.delta_directY * 0.28f * dt;  
	sn_interface.delta_directX -= sn_interface.delta_smoothX;
	sn_interface.delta_directY -= sn_interface.delta_smoothY;

	if(ifc->MouseBt[0].pressed)ifc->MouseBt[0].duration = ifc->c_start - ifc->MouseBt[0].timestamp;
	if(ifc->MouseBt[1].pressed)ifc->MouseBt[1].duration = ifc->c_start - ifc->MouseBt[1].timestamp;
	if(ifc->MouseBt[2].pressed)ifc->MouseBt[2].duration = ifc->c_start - ifc->MouseBt[2].timestamp;
	if(ifc->MouseBt[3].pressed)ifc->MouseBt[3].duration = ifc->c_start - ifc->MouseBt[3].timestamp;
	if(ifc->MouseBt[4].pressed)ifc->MouseBt[4].duration = ifc->c_start - ifc->MouseBt[4].timestamp;
	
	for(volatile int i = 0; i < 256; i++)
	{
		if(ifc->Keys[i].pressed)
		{
			ifc->Keys[i].duration += ifc->delta_time;
		}
	}

return Tick;
}

sn_Interface *mg_tick(void){
	sn_interface_tick(&sn_interface);
	return &sn_interface;
	}

bool mg_key(RAWINPUT* raw) {
    uint8_t code = (uint8_t)(raw->data.keyboard.MakeCode & 0xFF);
    if (!(raw->data.keyboard.Flags & RI_KEY_BREAK)) {
        input_pressed(&sn_interface.Keys[code], sn_interface.c_start);
        return false;
    } else {
        if(sn_interface.callbackup_fn)sn_interface.callbackup_fn((void*)&code);
		return input_released(&sn_interface.Keys[code], sn_interface.c_start);
    }
}
void mg_mouse(RAWINPUT* raw){
		if(raw->data.mouse.usFlags & MOUSE_MOVE_ABSOLUTE)
		{
			sn_interface.mdY = raw->data.mouse.lLastY - sn_interface.mY;
			sn_interface.mdX = raw->data.mouse.lLastX - sn_interface.mX;
		}
		else
		{
			sn_interface.mdY = raw->data.mouse.lLastY;
			sn_interface.mdX = raw->data.mouse.lLastX;
		}
		
		sn_interface.delta_directX += (float)sn_interface.mdX;
		sn_interface.delta_directY += (float)sn_interface.mdY;
		
		MOUSE_INPUT(0, RI_MOUSE_LEFT_BUTTON_DOWN, RI_MOUSE_LEFT_BUTTON_UP)
		MOUSE_INPUT(1, RI_MOUSE_RIGHT_BUTTON_DOWN, RI_MOUSE_RIGHT_BUTTON_UP)
		MOUSE_INPUT(2, RI_MOUSE_MIDDLE_BUTTON_DOWN, RI_MOUSE_MIDDLE_BUTTON_UP)
		MOUSE_INPUT(3, RI_MOUSE_BUTTON_4_DOWN, RI_MOUSE_BUTTON_4_UP)
		MOUSE_INPUT(4, RI_MOUSE_BUTTON_5_DOWN, RI_MOUSE_BUTTON_5_UP)

		if(raw->data.mouse.usButtonFlags & RI_MOUSE_WHEEL)
		{
			sn_interface.wheelDelta += (short)raw->data.mouse.usButtonData;
			sn_interface.baseexp += ((float)(short)raw->data.mouse.usButtonData)*.001f;
			sn_interface.base = 400.f * exp(sn_interface.baseexp);
			sn_interface.aspectH = sn_interface.base / sn_interface.destWidth; 		
			sn_interface.aspectV = sn_interface.base / sn_interface.destHeight; 
			
		}
	}


#endif
#ifdef __cplusplus
}
#endif

#endif