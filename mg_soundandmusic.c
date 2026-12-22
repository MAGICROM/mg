#include "miniaudio.h"
#include "mg_interface.h"
#include "mp_thread.h"

#include <stdio.h>

void callbackup_fn(void *arg)
{
    uint8_t* key = (uint8_t*)arg;
    if(*key == 0x44)PostMsg(888,msg_play,NULL);
    if(*key == 0x43)PostMsg(888,msg_music,NULL);
}

ma_sound music;
bool is_music_loaded = false;

static void analyzer_process_pcm_frames(ma_node* pNode, const float** ppFramesIn, ma_uint32* pFrameCountIn,
                                        float** ppFramesOut, ma_uint32* pFrameCountOut)
{
    ma_uint32 channels = ma_node_get_input_channels(pNode, 0);
    
    const float* pInL = ppFramesIn[0];
   
    float* pOutL = ppFramesOut[0];
   

    for (ma_uint32 i = 0; i < *pFrameCountIn; ++i) {
        pOutL[i*channels] = pInL[i*channels] * 0.1f;
        pOutL[i*channels+1] = pInL[i*channels+1] * 0.1f;
    }

    
}

static ma_node_vtable g_analyzer_vtable = {
    analyzer_process_pcm_frames,
    NULL, // Pas de calcul de taille de sortie custom
    1,    // 1 bus d'entrée
    1,    // 1 bus de sortie
    0     // Flags par défaut
};

void loop_audio(void *arg)
{
    ma_result result;
    ma_engine engine;
    sn_Interface * Itf = mg_get();

    result = ma_engine_init(NULL, &engine);
    if (result != MA_SUCCESS) {
        printf("Failed to initialize audio engine.");
        return;
    }
    
    ma_uint32 channels = ma_engine_get_channels(&engine);

    ma_node_config nodeConfig = ma_node_config_init();
    nodeConfig.vtable          = &g_analyzer_vtable;
    nodeConfig.pInputChannels  = &channels;
    nodeConfig.pOutputChannels = &channels;

    bool LOOP = true;
    ma_engine_play_sound(&engine, "assets/wav/Drink.wav", NULL);
    unsigned long msg_counter = 0;
    Itf->callbackup_fn = callbackup_fn;
    
    ma_node_base base;
    ma_node_init(ma_engine_get_node_graph(&engine), &nodeConfig, NULL, &base);
    ma_node_attach_output_bus(&base, 0, ma_engine_get_endpoint(&engine), 0);

    do
	{
		mp_sleep_ms(20);
		//Update();
		OndeMsg x;
        
		
		while(GetMsg(&msg_counter,&x))
		{
			if(x.port == 888)
			{
				if(x.msg == msg_stop)LOOP = false;
				if(x.msg == msg_play)
				{
					ma_engine_play_sound(&engine, "assets/wav/Drink.wav", NULL);
				}
				if(x.msg == msg_music)
				{
                    if (is_music_loaded) {
                        ma_sound_uninit(&music);
                        is_music_loaded = false;
                    }
                    result = ma_sound_init_from_file(
                        &engine,
                        "assets/ogg/C418_-_bps_-_01_aeiouw.flac",
                        MA_SOUND_FLAG_STREAM, // <-- C'est ce flag qui gère tout le buffering
                        NULL, NULL,
                        &music
                    );
                    if (result == MA_SUCCESS) {
                        ma_node_attach_output_bus(&music, 0, &base, 0);
                        ma_sound_set_looping(&music, MA_TRUE); // Optionnel : boucle la musique à l'infini
                        ma_sound_start(&music);
                        is_music_loaded = true;
                    }
				}
			}
		}
	} while (LOOP);
    
    
    
    ma_engine_uninit(&engine);

    return;
}

static mp_thread_t g_audio_thread;

int test_audio()
{
    mp_thread_create(&g_audio_thread,loop_audio,NULL);
    return 0;
}

int end_audio()
{
    PostMsg(888, msg_stop, NULL);
    mp_thread_join(g_audio_thread); // Bloque le thread principal jusqu'à la fin de ma_engine_uninit()
}

