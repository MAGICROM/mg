#include "miniaudio.h"
#include "mg_interface.h"
#include "mp_thread.h"

#include <stdio.h>

// ============================================================================
// CALLBACK DE TOUCHE RELEASE
// ============================================================================

void callbackup_fn(void *arg)
{
    uint8_t* key = (uint8_t*)arg;
    if(*key == 0x44)PostMsg(888,msg_play,NULL);
    if(*key == 0x43)PostMsg(888,msg_music,NULL);
}

// ============================================================================
// ezFFT
// ============================================================================

#include <stdio.h>
#include <math.h>
#include <string.h>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

#define NUM_BINS  1024             // 1024 bandes (2048 -> 11, 4096 -> 12 sur WIN_BITS)
#define WIN_SIZE  (NUM_BINS * 2)   // 2048 échantillons
#define WIN_BITS  11               // log2(WIN_SIZE) : 11 pour 2048, 12 pour 4096

// Le bus exact qui relie l'encodeur au décodeur (1 bande par sample)
typedef struct {
    int idx;     // Index de la bande (0 .. 1023)
    float R;     // Partie Réelle
    float I;     // Partie Imaginaire
} EzBus;

typedef struct {
    // --- TABLES PRÉCALCULÉES (Identiques aux ROM tables de Reaktor Core) ---
    float window[WIN_SIZE];        // Fenêtre Sinus (2048 floats)
    int interlace[WIN_SIZE];       // Table 11-bit reversal : 0, 1024, 512, 1536...
    int bit_rev[NUM_BINS];         // Bit-reversal 10 bits pour l'IFFT
    float tw_re[NUM_BINS];         // Cosinus précalculés
    float tw_im[NUM_BINS];         // Sinus précalculés

    // --- BUFFERS AUDIO & SPECTRAUX ---
    float in_ring[WIN_SIZE];       // Buffer circulaire d'entrée (2048)
    float out_ring[WIN_SIZE];      // Accumulateur Overlap-Add (2048)

    float enc_re[NUM_BINS];        // Bandes encodées prêtes (R)
    float enc_im[NUM_BINS];        // Bandes encodées prêtes (I)
    float dec_re[NUM_BINS];        // Bandes reçues du patch (R)
    float dec_im[NUM_BINS];        // Bandes reçues du patch (I)

    // Buffer de travail linéaire de 2048 floats : [0..1023] = Re, [1024..2047] = Im
    float work[WIN_SIZE];

    int cursor;                    // Horloge sample-par-sample (0 .. 1023)
} EzFFT;

// ============================================================================
// 1. INITIALISATION DES TABLES (WINDOW, INTERLACE, TWIDDLES)
// ============================================================================

static int reverse_bits(int x, int bits) {
    int r = 0;
    for (int i = 0; i < bits; i++) {
        r = (r << 1) | (x & 1);
        x >>= 1;
    }
    return r;
}

void ez_fft_init(EzFFT *st) {
    memset(st, 0, sizeof(EzFFT));

    // 1. Window (2048 floats) & Interlace (11-bit reversal : 0, 1024, 512, 1536...)
    for (int i = 0; i < WIN_SIZE; i++) {
        st->window[i]    = sinf((float)M_PI * (float)i / (float)WIN_SIZE);
        st->interlace[i] = reverse_bits(i, WIN_BITS);
    }

    // 2. Bit-reversal 10 bits (pour l'IFFT) & Twiddles (0 .. 1023)
    for (int k = 0; k < NUM_BINS; k++) {
        st->bit_rev[k] = reverse_bits(k, WIN_BITS - 1);
        float ang = -2.0f * (float)M_PI * (float)k / (float)WIN_SIZE;
        st->tw_re[k] = cosf(ang);
        st->tw_im[k] = sinf(ang);
    }
}

// ============================================================================
// 2. MOTEUR FFT / IFFT SANS TRIGONOMÉTRIE (UTILISE LES TWIDDLES PRÉCALCULÉS)
// ============================================================================
static void fft_core_tables(const EzFFT *st, float *re, float *im, int inverse) {
    float inv_sign = inverse ? -1.0f : 1.0f;

    for (int len = 2; len <= NUM_BINS; len <<= 1) {
        int half_len = len >> 1;
        // Pas dans la table twiddles (taille 2048 -> pas = 2048 / len)
        int tw_step = WIN_SIZE / len;

        for (int i = 0; i < NUM_BINS; i += len) {
            for (int k = 0; k < half_len; k++) {
                int tw_idx = k * tw_step;
                float wr = st->tw_re[tw_idx];
                float wi = st->tw_im[tw_idx] * inv_sign;

                int i0 = i + k;
                int i1 = i0 + half_len;

                float ur = re[i0], ui = im[i0];
                float vr = re[i1] * wr - im[i1] * wi;
                float vi = re[i1] * wi + im[i1] * wr;

                re[i0] = ur + vr;
                im[i0] = ui + vi;
                re[i1] = ur - vr;
                im[i1] = ui - vi;
            }
        }
    }
}

// ============================================================================
// 3. ENCODEUR CORE (UTILISE DIRECTEMENT LA TABLE INTERLACE)
// ============================================================================
// ============================================================================
// 3. ENCODEUR BASSE LATENCE (Calcule au tick 0 -> 0 cycle d'attente)
// ============================================================================
static void ez_fft_encode(EzFFT *st, float audio_in, EzBus *bus) {
    // 1. Dès le tick 0 (quand les 1024 samples du cycle précédent sont entrés),
    // on lance immédiatement la FFT pour sortir la bande 0 tout de suite !
    if (st->cursor == 0) {
        for (int i = 0; i < WIN_SIZE; i++) {
            st->work[st->interlace[i]] = st->in_ring[i] * st->window[i];
        }

        float *re = st->work;
        float *im = st->work + NUM_BINS;

        fft_core_tables(st, re, im, 0);

        int mid = NUM_BINS / 2;
        st->enc_re[0]   = re[0] + im[0];
        st->enc_im[0]   = re[0] - im[0];
        st->enc_re[mid] =  re[mid];
        st->enc_im[mid] = -im[mid];

        for (int k = 1; k < mid; k++) {
            int nk = NUM_BINS - k;
            float z1r = re[k],  z1i = im[k];
            float z2r = re[nk], z2i = im[nk];

            float er = 0.5f * (z1r + z2r), ei =  0.5f * (z1i - z2i);
            float or = 0.5f * (z1i + z2i), oi = -0.5f * (z1r - z2r);

            float wr = st->tw_re[k], wi = st->tw_im[k];
            float wr_o = wr * or - wi * oi;
            float wi_o = wr * oi + wi * or;

            st->enc_re[k]  =  er + wr_o;
            st->enc_im[k]  =  ei + wi_o;
            st->enc_re[nk] =  er - wr_o;
            st->enc_im[nk] = -ei + wi_o;
        }
    }

    // 2. Sortie immédiate de la bande courante (0..1023)
    bus->idx = st->cursor;
    bus->R   = st->enc_re[st->cursor];
    bus->I   = st->enc_im[st->cursor];

    // 3. Enregistrement du nouvel échantillon pour le prochain bloc
    int pos_low  = st->cursor;
    int pos_high = st->cursor + NUM_BINS;

    st->in_ring[pos_low]  = st->in_ring[pos_high];
    st->in_ring[pos_high] = audio_in;
}

// ============================================================================
// 4. DÉCODEUR CORE (UTILISE BIT_REV + TWIDDLES)
// ============================================================================
static float ez_fft_decode(EzFFT *st, EzBus bus) {
    st->dec_re[bus.idx] = bus.R;
    st->dec_im[bus.idx] = bus.I;

    int pos_low  = st->cursor;
    int pos_high = st->cursor + NUM_BINS;

    float audio_out = st->out_ring[pos_low];
    st->out_ring[pos_low]  = st->out_ring[pos_high];
    st->out_ring[pos_high] = 0.0f;

    if (st->cursor == NUM_BINS - 1) {
        int mid = NUM_BINS / 2;
        float *re = st->work;
        float *im = st->work + NUM_BINS;

        // 1. Ré-empaquetage symétrique directement en ordre bit-reversed dans work !
        float dc  = st->dec_re[0];
        float nyq = st->dec_im[0];

        re[st->bit_rev[0]]   = 0.5f * (dc + nyq);
        im[st->bit_rev[0]]   = 0.5f * (dc - nyq);
        re[st->bit_rev[mid]] =  st->dec_re[mid];
        im[st->bit_rev[mid]] = -st->dec_im[mid];

        for (int k = 1; k < mid; k++) {
            int nk = NUM_BINS - k;
            float re1 = st->dec_re[k],  im1 = st->dec_im[k];
            float re2 = st->dec_re[nk], im2 = st->dec_im[nk];
            float wr  = st->tw_re[k],   wi  = st->tw_im[k];

            float er = 0.5f * (re1 + re2), ei = 0.5f * (im1 - im2);
            float dr = 0.5f * (re1 - re2), di = 0.5f * (im1 + im2);

            float or = wi * dr - wr * di;
            float oi = wr * dr + wi * di;

            int rk  = st->bit_rev[k];
            int rnk = st->bit_rev[nk];

            re[rk]  = er + or;
            im[rk]  = ei + oi;
            re[rnk] = er - or;
            im[rnk] = oi - ei;
        }

        // 2. IFFT (aucun bit-reversal à faire, déjà permuté à l'étape 1 !)
        fft_core_tables(st, re, im, 1);

        // 3. Fenêtrage de synthèse + Overlap-Add
        float norm = 1.0f / (float)NUM_BINS;
        for (int k = 0; k < NUM_BINS; k++) {
            st->out_ring[2 * k]     += re[k] * st->window[2 * k]     * norm;
            st->out_ring[2 * k + 1] += im[k] * st->window[2 * k + 1] * norm;
        }
    }

    st->cursor = (st->cursor + 1) & (NUM_BINS - 1);
    return audio_out;
}


ma_sound music;
bool is_music_loaded = false;
EzFFT ez;
float delay[4096] = {0.0f};
int x = 0;    

static void analyzer_process_pcm_frames(ma_node* pNode, const float** ppFramesIn, ma_uint32* pFrameCountIn,
                                        float** ppFramesOut, ma_uint32* pFrameCountOut)
{
    ma_uint32 channels = ma_node_get_input_channels(pNode, 0);
    
    const float* pInL = ppFramesIn[0];
   
    float* pOutL = ppFramesOut[0];

    for (ma_uint32 i = 0; i < *pFrameCountIn; ++i) {

        EzBus bus;
        ez_fft_encode(&ez, pInL[i*channels], &bus);

        /*if (bus.idx > 10 && bus.idx < 50) {
            bus.R = 0.0f;
            bus.I = 0.0f;
        }*/

        float signal = ez_fft_decode(&ez, bus);
        
        delay[x] = pInL[i*channels];
        int y = (x - (3 * NUM_BINS)) & 4095; // 3071 échantillons !
        x = (x + 1) & 4095;

        pOutL[i*channels]   = pInL[i*channels] * 0.3f;
        pOutL[i*channels+1] = pInL[i*channels+1] * 0.3f;
        
    }
}

static ma_node_vtable g_analyzer_vtable = {
    analyzer_process_pcm_frames,
    NULL, // Pas de calcul de taille de sortie custom
    1,    // 1 bus d'entrée
    1,    // 1 bus de sortie
    0     // Flags par défaut
};

// ============================================================================
// AUDIO THREAD
// ============================================================================

void loop_audio(void *arg)
{
    ez_fft_init(&ez);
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

/*#include <stdio.h>
#include <math.h>
#include <string.h>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

#define NUM_BINS 1024             // 1024 bandes (comme ezFFT 1024)
#define WIN_SIZE (NUM_BINS * 2)   // 2048 échantillons (fenêtre sinus + interlace)

typedef struct {
    float re;
    float im;
} Complex;

// Le bus exact qui relie l'encodeur au décodeur dans Reaktor (1 bande par sample)
typedef struct {
    int idx;     // Index de la bande (0 .. 1023)
    float R;     // Partie Réelle
    float I;     // Partie Imaginaire
} EzBus;

typedef struct {
    float window[WIN_SIZE];       // Fenêtre Sinus (2048 floats)
    int interlace[WIN_SIZE];      // Table d'interlace (2048 ints)
    Complex twiddles[NUM_BINS];   // Racines de l'unité

    float in_ring[WIN_SIZE];      // Buffer d'entrée (2048)
    float out_ring[WIN_SIZE];     // Accumulateur Overlap-Add de sortie (2048)

    Complex enc_bins[NUM_BINS];   // Les 1024 bandes prêtes à être lues une par une
    Complex dec_bins[NUM_BINS];   // Les 1024 bandes reçues du patch avant synthèse
    Complex fft_buf[NUM_BINS];    // Buffer de travail interne FFT/IFFT

    int cursor;                   // Horloge sample-par-sample (0 .. 1023)
} EzFFT;

// ============================================================================
// 1. INITIALISATION (TABLES WINDOW & INTERLACE)
// ============================================================================
static int reverse_bits(int x, int bits) {
    int r = 0;
    for (int i = 0; i < bits; i++) {
        r = (r << 1) | (x & 1);
        x >>= 1;
    }
    return r;
}

// ============================================================================
// 1. INITIALISATION (FENÊTRE SINUS 2048 + TWIDDLES)
// ============================================================================
void ez_fft_init(EzFFT *st) {
    memset(st, 0, sizeof(EzFFT));

    for (int i = 0; i < WIN_SIZE; i++) {
        st->window[i] = sinf((float)M_PI * (float)i / (float)WIN_SIZE);
        int rev = reverse_bits(i >> 1, 10);
        st->interlace[i] = (rev << 1) | (i & 1);
    }

    for (int k = 0; k < NUM_BINS; k++) {
        float ang = -2.0f * (float)M_PI * (float)k / (float)WIN_SIZE;
        st->twiddles[k].re = cosf(ang);
        st->twiddles[k].im = sinf(ang);
    }
}

// ============================================================================
// 2. MOTEUR FFT / IFFT COMPLET (AVEC BIT-REVERSAL INTÉGRÉ)
// ============================================================================
static void fft_core(Complex *buf, int inverse) {
    // Permutation Bit-Reversal (indispensable autant pour la FFT que pour l'IFFT)
    int j = 0;
    for (int i = 0; i < NUM_BINS; i++) {
        if (i < j) {
            Complex tmp = buf[i];
            buf[i] = buf[j];
            buf[j] = tmp;
        }
        int m = NUM_BINS >> 1;
        while (m >= 1 && j >= m) {
            j -= m;
            m >>= 1;
        }
        j += m;
    }

    float sign = inverse ? 1.0f : -1.0f;
    for (int len = 2; len <= NUM_BINS; len <<= 1) {
        float ang = sign * 2.0f * (float)M_PI / (float)len;
        Complex wlen = { cosf(ang), sinf(ang) };
        for (int i = 0; i < NUM_BINS; i += len) {
            Complex w = { 1.0f, 0.0f };
            for (int k = 0; k < len / 2; k++) {
                Complex u = buf[i + k];
                Complex v = {
                    buf[i + k + len / 2].re * w.re - buf[i + k + len / 2].im * w.im,
                    buf[i + k + len / 2].re * w.im + buf[i + k + len / 2].im * w.re
                };
                buf[i + k].re = u.re + v.re;
                buf[i + k].im = u.im + v.im;
                buf[i + k + len / 2].re = u.re - v.re;
                buf[i + k + len / 2].im = u.im - v.im;

                float next_re = w.re * wlen.re - w.im * wlen.im;
                w.im = w.re * wlen.im + w.im * wlen.re;
                w.re = next_re;
            }
        }
    }
}

// ============================================================================
// 3. ENCODEUR VÉRIFIÉ (Sort une seule paire R et I à chaque sample)
// ============================================================================
void ez_fft_encode(EzFFT *st, float audio_in, EzBus *bus) {
    int pos_low  = st->cursor;
    int pos_high = st->cursor + NUM_BINS;

    st->in_ring[pos_low]  = st->in_ring[pos_high];
    st->in_ring[pos_high] = audio_in;

    bus->idx = st->cursor;
    bus->R   = st->enc_bins[st->cursor].re;
    bus->I   = st->enc_bins[st->cursor].im;

    if (st->cursor == NUM_BINS - 1) {
        for (int k = 0; k < NUM_BINS; k++) {
            st->fft_buf[k].re = st->in_ring[2 * k]     * st->window[2 * k];
            st->fft_buf[k].im = st->in_ring[2 * k + 1] * st->window[2 * k + 1];
        }

        fft_core(st->fft_buf, 0);

        int mid = NUM_BINS / 2;

        // 1. DC (idx 0.re) et Nyquist (idx 0.im)
        st->enc_bins[0].re = st->fft_buf[0].re + st->fft_buf[0].im;
        st->enc_bins[0].im = st->fft_buf[0].re - st->fft_buf[0].im;

        // 2. Bande centrale k = 512
        st->enc_bins[mid].re =  st->fft_buf[mid].re;
        st->enc_bins[mid].im = -st->fft_buf[mid].im;

        // 3. Paires symétriques exactes (k et 1024 - k)
        for (int k = 1; k < mid; k++) {
            int nk = NUM_BINS - k;
            Complex z1 = st->fft_buf[k];
            Complex z2 = st->fft_buf[nk];

            Complex even = { 0.5f * (z1.re + z2.re),  0.5f * (z1.im - z2.im) };
            Complex odd  = { 0.5f * (z1.im + z2.im), -0.5f * (z1.re - z2.re) };
            Complex w    = st->twiddles[k];

            float wr_o = w.re * odd.re - w.im * odd.im;
            float wi_o = w.re * odd.im + w.im * odd.re;

            st->enc_bins[k].re  =  even.re + wr_o;
            st->enc_bins[k].im  =  even.im + wi_o;
            st->enc_bins[nk].re =  even.re - wr_o;
            st->enc_bins[nk].im = -even.im + wi_o;
        }
    }
}

// ============================================================================
// 4. DÉCODEUR VÉRIFIÉ (Reçoit R et I et restitue le sample audio pur)
// ============================================================================
float ez_fft_decode(EzFFT *st, EzBus bus) {
    // 1. Stocker la bande modifiée par votre patch
    st->dec_bins[bus.idx].re = bus.R;
    st->dec_bins[bus.idx].im = bus.I;

    // 2. Lire l'échantillon prêt et libérer la place AVANT la nouvelle synthèse !
    int pos_low  = st->cursor;
    int pos_high = st->cursor + NUM_BINS;

    float audio_out = st->out_ring[pos_low];
    st->out_ring[pos_low]  = st->out_ring[pos_high];
    st->out_ring[pos_high] = 0.0f;

    // 3. Quand les 1024 bandes sont reçues, on synthétise et on additionne dans out_ring[0..2047]
    if (st->cursor == NUM_BINS - 1) {
        int mid = NUM_BINS / 2;
        float dc  = st->dec_bins[0].re;
        float nyq = st->dec_bins[0].im;

        st->fft_buf[0].re   = 0.5f * (dc + nyq);
        st->fft_buf[0].im   = 0.5f * (dc - nyq);
        st->fft_buf[mid].re =  st->dec_bins[mid].re;
        st->fft_buf[mid].im = -st->dec_bins[mid].im;

        for (int k = 1; k < mid; k++) {
            int nk = NUM_BINS - k;
            float re1 = st->dec_bins[k].re,  im1 = st->dec_bins[k].im;
            float re2 = st->dec_bins[nk].re, im2 = st->dec_bins[nk].im;
            Complex w = st->twiddles[k];

            Complex e_out = { 0.5f * (re1 + re2), 0.5f * (im1 - im2) };
            Complex d_out = { 0.5f * (re1 - re2), 0.5f * (im1 + im2) };
            Complex o_out = {
                w.im * d_out.re - w.re * d_out.im,
                w.re * d_out.re + w.im * d_out.im
            };

            st->fft_buf[k].re  = e_out.re + o_out.re;
            st->fft_buf[k].im  = e_out.im + o_out.im;
            st->fft_buf[nk].re = e_out.re - o_out.re;
            st->fft_buf[nk].im = o_out.im - e_out.im;
        }

        fft_core(st->fft_buf, 1);

        float norm = 1.0f / (float)NUM_BINS;
        for (int k = 0; k < NUM_BINS; k++) {
            st->out_ring[2 * k]     += st->fft_buf[k].re * st->window[2 * k]     * norm;
            st->out_ring[2 * k + 1] += st->fft_buf[k].im * st->window[2 * k + 1] * norm;
        }
    }

    st->cursor = (st->cursor + 1) & (NUM_BINS - 1);
    return audio_out;
}
    
void ez_fft_encode(EzFFT *st, float audio_in, EzBus *bus) {
    int pos_low  = st->cursor;
    int pos_high = st->cursor + NUM_BINS;

    st->in_ring[pos_low]  = st->in_ring[pos_high];
    st->in_ring[pos_high] = audio_in;

    bus->idx = st->cursor;
    bus->R   = st->enc_re[st->cursor];
    bus->I   = st->enc_im[st->cursor];

    if (st->cursor == NUM_BINS - 1) {
        // 1. Fenêtrage + Interlace en une seule passe !
        // work[0..1023] reçoit les pairs bit-reversed (Re)
        // work[1024..2047] reçoit les impairs bit-reversed (Im)
        for (int i = 0; i < WIN_SIZE; i++) {
            st->work[st->interlace[i]] = st->in_ring[i] * st->window[i];
        }

        float *re = st->work;
        float *im = st->work + NUM_BINS;

        // 2. FFT directe (aucun bit-reversal nécessaire, déjà fait par interlace !)
        fft_core_tables(st, re, im, 0);

        // 3. Désempaquetage vers enc_re / enc_im
        int mid = NUM_BINS / 2;
        st->enc_re[0]   = re[0] + im[0];
        st->enc_im[0]   = re[0] - im[0]; // Nyquist
        st->enc_re[mid] =  re[mid];
        st->enc_im[mid] = -im[mid];

        for (int k = 1; k < mid; k++) {
            int nk = NUM_BINS - k;
            float z1r = re[k],  z1i = im[k];
            float z2r = re[nk], z2i = im[nk];

            float er = 0.5f * (z1r + z2r), ei =  0.5f * (z1i - z2i);
            float or = 0.5f * (z1i + z2i), oi = -0.5f * (z1r - z2r);

            float wr = st->tw_re[k], wi = st->tw_im[k];
            float wr_o = wr * or - wi * oi;
            float wi_o = wr * oi + wi * or;

            st->enc_re[k]  =  er + wr_o;
            st->enc_im[k]  =  ei + wi_o;
            st->enc_re[nk] =  er - wr_o;
            st->enc_im[nk] = -ei + wi_o;
        }
    }
}*/