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
}

// ============================================================================
// AFFICHER L'EQUALISEUR DANS TV
// ============================================================================

// Tableau partagé entre le thread audio et le thread graphique
static float g_spectrum[NUM_BINS] = {0};

// Dans ta boucle for (i = 0 .. *pFrameCountIn) :
EzBus bus;
ez_fft_encode(&ez, pInL[i * channels], &bus);

// Calcul de l'amplitude et lissage (attaque instantanée, relâchement doux)
float mag = sqrtf(bus.R * bus.R + bus.I * bus.I) * 0.05f;
if (mag > g_spectrum[bus.idx]) {
    g_spectrum[bus.idx] = mag;
} else {
    g_spectrum[bus.idx] *= 0.92f; // Inertie visuelle
}

void draw_spectrum_to_tv(void) {
    // 1. Effacer l'écran TV en noir (ABGR / RGBA selon ton format VkFormat)
    memset(g_tv_vram.pixels, 0, TV_WIDTH * TV_HEIGHT * sizeof(uint32_t));

    // 2. Dessiner une barre verticale pour chaque colonne X de la TV
    for (int x = 0; x < TV_WIDTH; x++) {
        // Mapping logarithmique des fréquences (bandes 1 à 511)
        float norm_x = (float)x / (float)TV_WIDTH;
        int bin = (int)(powf(511.0f, norm_x));
        if (bin < 1) bin = 1;
        if (bin >= NUM_BINS / 2) bin = NUM_BINS / 2 - 1;

        int bar_height = (int)(g_spectrum[bin] * (float)TV_HEIGHT);
        if (bar_height > TV_HEIGHT) bar_height = TV_HEIGHT;

        // Dessin de la colonne de bas en haut (vert phosphore)
        for (int y = TV_HEIGHT - bar_height; y < TV_HEIGHT; y++) {
            g_tv_vram.pixels[y * TV_WIDTH + x] = 0xFF00FF44;
        }
    }

    g_tv_vram.dirty = true; // Déclenche ton upload Vulkan à la prochaine frame !
}

// ============================================================================
// 1. SPECTRAL FREEZE
// ============================================================================

// • Chaque bande fréquentielle conserve son volume exact (mag), mais son onde sinusoïdale continue d'osciller de manière fluide d'une trame à l'autre sans saut de phase.
// • Résultat sonore : Un son lisse, continu et infini (comme une nappe d'orgue ou de violons), sans le bourdonnement métallique de 43 Hz.


// État persistant (à mettre dans ta structure ou en static)
static float freeze_mag[NUM_BINS]   = {0};
static float freeze_phase[NUM_BINS] = {0};
static bool  was_frozen = false;

// Dans ta boucle audio, entre ez_fft_encode et ez_fft_decode :
bool freeze_active = true; // Pilote ce booléen avec une touche ou l'état du jeu

if (freeze_active) {
    if (!was_frozen) {
        // Capture de l'amplitude et de la phase courante de la bande
        freeze_mag[bus.idx]   = hypotf(bus.R, bus.I);
        freeze_phase[bus.idx] = atan2f(bus.I, bus.R);
    } else {
        // Avance naturelle de la phase de chaque bande (pi * k / NUM_BINS par trame)
        float phase_step = (float)M_PI * (float)bus.idx / (float)NUM_BINS;
        freeze_phase[bus.idx] += phase_step;
        if (freeze_phase[bus.idx] > (float)M_PI) freeze_phase[bus.idx] -= 2.0f * (float)M_PI;

        bus.R = freeze_mag[bus.idx] * cosf(freeze_phase[bus.idx]);
        bus.I = freeze_mag[bus.idx] * sinf(freeze_phase[bus.idx]);
    }
}
if (bus.idx == NUM_BINS - 1) was_frozen = freeze_active;

// ============================================================================
// 2. Spectral Gate avec lissage
// ============================================================================

// Contrairement au gate brutal, on applique un lissage temporel (release) sur 
// l'enveloppe de chaque bande pour éviter le cliquetis « bulles d'eau ».

static float env[NUM_BINS] = {0};
float threshold = 1.2f; // Seuil de déclenchement
float release   = 0.85f; // Inertie (0.0 = brutal, 0.95 = très doux)

float mag = hypotf(bus.R, bus.I);
float target_gain = (mag >= threshold) ? 1.0f : 0.0f;

// Lissage attaque rapide / relâchement doux
if (target_gain > env[bus.idx]) {
    env[bus.idx] = target_gain;
} else {
    env[bus.idx] = env[bus.idx] * release + target_gain * (1.0f - release);
}

bus.R *= env[bus.idx];
bus.I *= env[bus.idx];

// ============================================================================
// 3. Décalage de fréquences (Frequency Shifter / Voix malade ou robotique)
// ============================================================================

// Déplace toutes les bandes vers le haut ou le bas (shift en nombre de bandes). 
// Contrairement à un pitch shifter musical, cela détruit les rapports harmoniques 
// et donne immédiatement une voix métallique, extraterrestre ou désorientée 
// (parfait pour un personnage malade ou empoisonné).

static float shift_re[NUM_BINS] = {0};
static float shift_im[NUM_BINS] = {0};

// 1. On stocke le spectre entrant au fur et à mesure
shift_re[bus.idx] = bus.R;
shift_im[bus.idx] = bus.I;

// 2. On lit une bande décalée (ex: -12 bandes vers les graves, ou +15 vers les aigus)
int shift = -12; 
int src_idx = bus.idx - shift;

if (src_idx >= 1 && src_idx < NUM_BINS) {
    bus.R = shift_re[src_idx];
    bus.I = shift_im[src_idx];
} else {
    bus.R = 0.0f;
    bus.I = 0.0f;
}

// ============================================================================
// 4. Effet « Tête qui tourne / Malade » (Peigne spectral modulé)
// ============================================================================

// Un LFO lent balaye un filtre en peigne directement dans le domaine fréquentiel 
// (certaines bandes sont creusées pendant que d'autres sont amplifiées), créant une 
// sensation de vertige ou d'oreille bouchée modulable via sickness (0.0f à 1.0f).

static float lfo_phase = 0.0f;
float sickness = 0.8f; // 0.0 = sain, 1.0 = très malade

// Avance lente du LFO une fois par trame
if (bus.idx == 0) {
    lfo_phase += 0.05f;
    if (lfo_phase > 2.0f * (float)M_PI) lfo_phase -= 2.0f * (float)M_PI;
}

// Ondulation sinusoïdale à travers les bandes fréquentielles + atténuation des aigus
float comb = 0.5f + 0.5f * sinf((float)bus.idx * 0.15f + lfo_phase);
float lowpass = 1.0f - (sickness * ((float)bus.idx / (float)NUM_BINS));
if (lowpass < 0.0f) lowpass = 0.0f;

float gain = (1.0f - sickness) + sickness * (comb * lowpass);

bus.R *= gain;
bus.I *= gain;

// ============================================================================
// 5. Phase Vocoder (Time-Stretching)
// ============================================================================

// Si tu enregistres une séquence de X trames spectrales consécutives (par exemple toutes les trames 
// d'un sample audio analysé par ez_fft_encode), tu peux ensuite relire cette table à n'importe 
// quelle vitesse (speed = 0.25f pour ralentir 4×, speed = 2.0f pour accélérer 2×, ou même en marche 
// arrière speed = -1.0f) sans changer d'un seul demi-ton la hauteur (le pitch) !

// 1. La Magnitude (mag[t][k]) : que l'on interpole linéairement entre la trame t0 et t1 selon la position décimale de lecture (frac).
// 2. La différence de phase (delta_phase[t][k]) (la fréquence instantanée vraie de la bande entre la trame t-1 et t) : 
// plutôt que d'interpoler la phase brute, on accumule cette vitesse de phase dans un accumulateur de phase de synthèse (synth_phase[k]).

#define MAX_FRAMES 512 // ~11.8 secondes d'audio analysé (512 * 1024 samples @ 44.1kHz)

typedef struct {
    float mag[MAX_FRAMES][NUM_BINS];
    float dphase[MAX_FRAMES][NUM_BINS]; // Vitesse de phase entre deux trames
    float prev_phase[NUM_BINS];
    float synth_phase[NUM_BINS];
    int total_frames;
    float play_head; // Position de lecture flottante (0.0 .. total_frames - 1)
} SpectralStretch;

// --- ÉTAPE 1 : ENREGISTREMENT DES TRAMES (Analyse) ---
void stretch_record_bin(SpectralStretch *st, EzBus bus) {
    if (st->total_frames >= MAX_FRAMES) return;

    int f = st->total_frames;
    int k = bus.idx;

    float mag   = hypotf(bus.R, bus.I);
    float phase = atan2f(bus.I, bus.R);

    // Calcul de l'avance de phase réelle par rapport à la trame précédente
    float dp = phase - st->prev_phase[k];
    st->prev_phase[k] = phase;

    // Ramener dp dans [-PI, PI] (Phase Unwrapping)
    while (dp >  (float)M_PI) dp -= 2.0f * (float)M_PI;
    while (dp < -(float)M_PI) dp += 2.0f * (float)M_PI;

    st->mag[f][k]    = mag;
    st->dphase[f][k] = dp;

    if (k == NUM_BINS - 1) st->total_frames++;
}

// --- ÉTAPE 2 : LECTURE A VITESSE VARIABLE SANS CHANGER LE PITCH ---
void stretch_play_bin(SpectralStretch *st, EzBus *bus, float speed) {
    if (st->total_frames < 2) return;

    int k = bus->idx;
    int f0 = (int)st->play_head;
    int f1 = (f0 + 1) % st->total_frames;
    float frac = st->play_head - (float)f0;

    // 1. Interpolation linéaire des magnitudes entre la trame f0 et f1
    float mag = st->mag[f0][k] * (1.0f - frac) + st->mag[f1][k] * frac;

    // 2. Accumulation continue de la vitesse de phase (conserve le pitch exact !)
    st->synth_phase[k] += st->dphase[f0][k];
    if (st->synth_phase[k] >  (float)M_PI) st->synth_phase[k] -= 2.0f * (float)M_PI;
    if (st->synth_phase[k] < -(float)M_PI) st->synth_phase[k] += 2.0f * (float)M_PI;

    // 3. Reconversion Polaire -> Cartésien pour ez_fft_decode
    bus->R = mag * cosf(st->synth_phase[k]);
    bus->I = mag * sinf(st->synth_phase[k]);

    // Avancer la tête de lecture une fois par trame complète (au tick 1023)
    if (k == NUM_BINS - 1) {
        st->play_head += speed; // ex: 0.25f = 4x plus lent, 1.0f = normal, 2.0f = 2x plus vite
        while (st->play_head >= (float)st->total_frames) st->play_head -= (float)st->total_frames;
        while (st->play_head < 0.0f) st->play_head += (float)st->total_frames;
    }
}

// ============================================================================
// 6. Le verrouillage de phase vertical (Phase Locking), 
// inventé par Miller Puckette puis perfectionné par Laroche & Dolson
// ============================================================================

// 1. Détecter les pics spectraux : On cherche les bandes p qui sont des maximums locaux d'amplitude 
//    (mag[p] > mag[p-1] et mag[p] > mag[p+1]). Chaque pic représente une vraie harmonique.
// 2. Propager la phase uniquement sur les pics : Seul le pic p avance sa phase normalement (synth_phase[p] += dphase[p]).
// 3. Verrouiller les voisines sur leur pic : Toutes les bandes k situées dans la zone d'influence 
//    du pic p copient la phase de synthèse du pic, en conservant simplement l'écart de phase d'origine mesuré à l'analyse :

// À ajouter dans la structure SpectralStretch :
// float orig_phase[MAX_FRAMES][NUM_BINS]; // Phase brute enregistrée à l'analyse
// float frame_mag[NUM_BINS];              // Magnitudes interpolées de la trame courante
// float frame_orig_p[NUM_BINS];           // Phases d'origine de la trame courante

void stretch_play_locked(SpectralStretch *st, EzBus *bus, float speed) {
    if (st->total_frames < 2) return;

    int k = bus->idx;
    int f0 = (int)st->play_head;
    int f1 = (f0 + 1) % st->total_frames;
    float frac = st->play_head - (float)f0;

    // 1. On stocke la magnitude interpolée de la bande k
    st->frame_mag[k] = st->mag[f0][k] * (1.0f - frac) + st->mag[f1][k] * frac;

    // 2. Une fois les 1024 magnitudes de la trame prêtes (au tick 1023),
    //    on applique le Phase Locking vertical sur tout le spectre !
    if (k == NUM_BINS - 1) {
        int last_peak = 0;

        for (int i = 0; i < NUM_BINS; i++) {
            // Est-ce que la bande `i` est un pic spectral local ?
            bool is_peak = (i == 0 || st->frame_mag[i] >= st->frame_mag[i - 1]) &&
                           (i == NUM_BINS - 1 || st->frame_mag[i] >= st->frame_mag[i + 1]);

            if (is_peak) {
                last_peak = i;
                // Le pic avance sa phase normalement selon sa vitesse enregistrée
                st->synth_phase[i] += st->dphase[f0][i];
            } else {
                // La bande voisine se verrouille sur la phase du pic le plus proche !
                // (Pour encore plus de précision, on peut chercher le pic le plus proche entre gauche et droite)
                float phase_offset = st->orig_phase[f0][i] - st->orig_phase[f0][last_peak];
                st->synth_phase[i] = st->synth_phase[last_peak] + phase_offset;
            }

            // Garder la phase dans [-PI, PI]
            while (st->synth_phase[i] >  (float)M_PI) st->synth_phase[i] -= 2.0f * (float)M_PI;
            while (st->synth_phase[i] < -(float)M_PI) st->synth_phase[i] += 2.0f * (float)M_PI;
        }

        // Avancer la tête de lecture
        st->play_head += speed;
        while (st->play_head >= (float)st->total_frames) st->play_head -= (float)st->total_frames;
        while (st->play_head < 0.0f) st->play_head += (float)st->total_frames;
    }

    // 3. Reconversion Polaire -> Cartésien (avec 1 trame de décalage pour lire frame_mag calculé au tick 1023)
    bus->R = st->frame_mag[k] * cosf(st->synth_phase[k]);
    bus->I = st->frame_mag[k] * sinf(st->synth_phase[k]);
}

// ============================================================================
// 7. La détection de transitoires (Transient Phase Reset)
// ============================================================================

// À ajouter dans la structure SpectralStretch :
// float avg_flux;             // Moyenne glissante du flux spectral
// int last_transient_frame;   // Évite de redéclencher deux fois sur le même coup

// Dans stretch_play_locked, au tick k == NUM_BINS - 1 :
if (k == NUM_BINS - 1) {
    // --- A. CALCUL DU FLUX SPECTRAL (Détection d'attaque) ---
    float current_flux = 0.0f;
    int prev_f = (f0 > 0) ? (f0 - 1) : 0;

    for (int i = 1; i < NUM_BINS; i++) {
        float diff = st->mag[f0][i] - st->mag[prev_f][i];
        if (diff > 0.0f) {
            current_flux += diff; // On ne somme que les augmentations d'énergie
        }
    }

    // Seuil adaptatif : le flux actuel est-il 2.5x supérieur à la moyenne récente ?
    // (Avec un délai réfractaire de 3 trames pour ne pas re-trigger la queue du coup)
    bool is_transient = (current_flux > st->avg_flux * 2.5f) &&
                        (current_flux > 10.0f) && // Seuil plancher anti-bruit de fond
                        (abs(f0 - st->last_transient_frame) > 3);

    // Mise à jour de la moyenne glissante du flux (inertie douce)
    st->avg_flux = st->avg_flux * 0.85f + current_flux * 0.15f;

    if (is_transient) {
        // --- B. TRANSIENT RESET : Réinitialisation chirurgicale des phases ! ---
        st->last_transient_frame = f0;
        for (int i = 0; i < NUM_BINS; i++) {
            st->synth_phase[i] = st->orig_phase[f0][i];
        }
    } else {
        // --- C. PHASE LOCKING VERTICAL CLASSIQUE (Hors attaque) ---
        int last_peak = 0;
        for (int i = 0; i < NUM_BINS; i++) {
            bool is_peak = (i == 0 || st->frame_mag[i] >= st->frame_mag[i - 1]) &&
                           (i == NUM_BINS - 1 || st->frame_mag[i] >= st->frame_mag[i + 1]);

            if (is_peak) {
                last_peak = i;
                st->synth_phase[i] += st->dphase[f0][i];
            } else {
                float phase_offset = st->orig_phase[f0][i] - st->orig_phase[f0][last_peak];
                st->synth_phase[i] = st->synth_phase[last_peak] + phase_offset;
            }

            while (st->synth_phase[i] >  (float)M_PI) st->synth_phase[i] -= 2.0f * (float)M_PI;
            while (st->synth_phase[i] < -(float)M_PI) st->synth_phase[i] += 2.0f * (float)M_PI;
        }
    }

    // Avancer la tête de lecture
    st->play_head += speed;
    while (st->play_head >= (float)st->total_frames) st->play_head -= (float)st->total_frames;
    while (st->play_head < 0.0f) st->play_head += (float)st->total_frames;
}

// ============================================================================
// 8. Le Pitch-Shifting sans changer la durée
// ============================================================================

#define RESAMPLE_RING_SIZE 4096 // Doit être une puissance de 2 (> 2 * NUM_BINS)

typedef struct {
    SpectralStretch stretch; // Ton moteur Time-Stretch avec Phase Locking + Transient Reset
    EzFFT ez;                // Ton moteur ezFFT 1024

    float resample_ring[RESAMPLE_RING_SIZE];
    int write_pos;           // Curseur d'écriture (alimenté par ez_fft_decode)
    double read_pos;         // Curseur de lecture fractionnaire (double pour zéro dérive)
} PitchShifter;


// a. INTERPOLATION CUBIQUE DE HERMITE (Haute fidélité audio)

static inline float hermite_interp(float x0, float x1, float x2, float x3, float t) {
    float c0 = x1;
    float c1 = 0.5f * (x2 - x0);
    float c2 = x0 - 2.5f * x1 + 2.0f * x2 - 0.5f * x3;
    float c3 = 0.5f * (x3 - x0) + 1.5f * (x1 - x2);
    return ((c3 * t + c2) * t + c1) * t + c0;
}


// b. GÉNÉRATION D'UN ÉCHANTILLON PITCH-SHIFTÉ (SANS CHANGER LA DURÉE)

// `semitones` : -12.0f à +12.0f (0.0f = pitch original)
float pitch_shifter_process_sample(PitchShifter *ps, float semitones) {
    float pitch_ratio = powf(2.0f, semitones / 12.0f);
    float stretch_speed = 1.0f / pitch_ratio; // Compensation exacte de la durée !

    // 1. On génère des échantillons depuis le Time-Stretch tant que le curseur de lecture
    //    n'a pas au moins 4 échantillons d'avance devant lui (pour l'interpolation cubique)
    while ((double)ps->write_pos - ps->read_pos < 4.0) {
        EzBus bus;
        bus.idx = ps->ez.cursor;

        // Lecture d'une bande étirée à `stretch_speed`
        stretch_play_locked(&ps->stretch, &bus, stretch_speed);

        // Synthèse temporelle via ezFFT
        float stretched_sample = ez_fft_decode(&ps->ez, bus);

        ps->resample_ring[ps->write_pos & (RESAMPLE_RING_SIZE - 1)] = stretched_sample;
        ps->write_pos++;
    }

    // 2. Lecture interpolée (Hermite 4 points) à la vitesse `pitch_ratio`
    int idx1 = (int)ps->read_pos;
    float frac = (float)(ps->read_pos - (double)idx1);

    float s0 = ps->resample_ring[(idx1 - 1) & (RESAMPLE_RING_SIZE - 1)];
    float s1 = ps->resample_ring[(idx1)     & (RESAMPLE_RING_SIZE - 1)];
    float s2 = ps->resample_ring[(idx1 + 1) & (RESAMPLE_RING_SIZE - 1)];
    float s3 = ps->resample_ring[(idx1 + 2) & (RESAMPLE_RING_SIZE - 1)];

    float output_sample = hermite_interp(s0, s1, s2, s3, frac);

    // 3. Avancer la tête de lecture de `pitch_ratio` échantillons
    ps->read_pos += (double)pitch_ratio;

    return output_sample;
}

// ============================================================================
// 9. Le Pitch-Shifting sans changer la durée
// ============================================================================

// Bonus gratuit pour mon DAW Onde : le paramètre formant_shift

// Applique la préservation des formants sur `frame_mag[0..NUM_BINS-1]`
// `pitch_ratio` : powf(2.0f, semitones / 12.0f)
// `formant_shift` : 1.0f = préservation naturelle (0.8f = voix plus grave/masculine, 1.25f = voix plus aiguë/féminine)
void apply_formant_preservation(float *frame_mag, int num_bins, float pitch_ratio, float formant_shift) {
    float env[NUM_BINS];
    int half_win = 12; // Largeur de lissage (~500 Hz de chaque côté à 44.1 kHz)

    // 1. Extraction de l'enveloppe spectrale lisse E(k)
    for (int i = 0; i < num_bins; i++) {
        float sum = 0.0f;
        int count = 0;
        int start = (i - half_win < 0) ? 0 : (i - half_win);
        int end   = (i + half_win >= num_bins) ? (num_bins - 1) : (i + half_win);

        for (int j = start; j <= end; j++) {
            sum += frame_mag[j];
            count++;
        }
        env[i] = sum / (float)count;
    }

    // 2. Pré-compensation de l'enveloppe avant le ré-échantillonnage
    float total_ratio = pitch_ratio / formant_shift;

    for (int i = 1; i < num_bins; i++) {
        // Index cible dans l'enveloppe d'origine
        float target_idx = (float)i * total_ratio;

        if (target_idx < (float)(num_bins - 1)) {
            int i0 = (int)target_idx;
            float frac = target_idx - (float)i0;
            // Interpolation linéaire de l'enveloppe cible
            float target_env = env[i0] * (1.0f - frac) + env[i0 + 1] * frac;

            // Correction du gain de la bande (avec sécurité anti-division par zéro)
            float gain = target_env / (env[i] + 1e-5f);

            // Limitation du boost max (+18 dB = 8.0f) pour éviter d'amplifier le bruit de fond
            if (gain > 8.0f) gain = 8.0f;

            frame_mag[i] *= gain;
        } else {
            // Au-delà de Nyquist, on atténue proprement
            frame_mag[i] *= 0.0f;
        }
    }
}

// ============================================================================
// 10. CEPSTRUM
// ============================================================================

// inventé par Bogert, Healy et Tukey en 1963

// Lorsqu'ils ont découvert que prendre la transformée de Fourier du logarithme 
// d'un spectre permettait de révéler des échos ou des harmoniques, ils ont trouvé amusant de 
// renverser les syllabes des mots habituels du traitement du signal pour éviter toute confusion dans leurs équations

// • Spectrum → Cepstrum
// • Frequency → Quefrency
// • Phase → Saphe
// • Filtering → Liftering
// • Analysis → Alanysis

// Plutôt que d'appeler une FFT complexe supplémentaire sur les 1024 bandes, on peut calculer les 32 premiers 
// coefficients cepstraux (CEPSTRUM_ORDER = 32) directement par une Transformée en Cosinus Discrète (DCT) précalculée. 
// C'est minuscule, exact, et ça s'intègre directement dans ta fonction apply_formant_preservation :

#define CEPSTRUM_ORDER 32 // Plus c'est petit (20-35), plus l'enveloppe est lisse

// Extrait l'enveloppe exacte des formants `env[0..num_bins-1]` via le Cepstre Réel
void extract_cepstral_envelope(const float *frame_mag, float *env, int num_bins) {
    float log_mag[NUM_BINS];
    float cepstrum[CEPSTRUM_ORDER];

    // 1. Passage en échelle logarithmique (transforme la multiplication en addition)
    for (int k = 0; k < num_bins; k++) {
        log_mag[k] = logf(frame_mag[k] + 1e-6f);
    }

    // 2. Calcul des basses quéfrences (Liftrage passe-bas : on ne garde que 0..31)
    float scale = 2.0f / (float)num_bins;
    for (int q = 0; q < CEPSTRUM_ORDER; q++) {
        float sum = 0.0f;
        for (int k = 0; k < num_bins; k++) {
            sum += log_mag[k] * cosf((float)M_PI * (float)q * (float)k / (float)num_bins);
        }
        cepstrum[q] = sum * scale;
    }
    cepstrum[0] *= 0.5f; // Ajustement du terme DC cepstral

    // 3. Reconstruction de l'enveloppe logarithmique lisse + retour linéaire via expf()
    for (int k = 0; k < num_bins; k++) {
        float log_env = 0.0f;
        for (int q = 0; q < CEPSTRUM_ORDER; q++) {
            log_env += cepstrum[q] * cosf((float)M_PI * (float)q * (float)k / (float)num_bins);
        }
        env[k] = expf(log_env);
    }
}

#include <math.h>

#define NUM_BINS       1024
#define CEPSTRUM_ORDER 32

typedef struct {
    // Table précalculée : 32 * 1024 * 4 octets = 128 Ko
    float dct_cos[CEPSTRUM_ORDER][NUM_BINS];
} CepstrumTable;


// a. INITIALISATION (À appeler une seule fois au démarrage)

void cepstrum_init(CepstrumTable *ct) {
    for (int q = 0; q < CEPSTRUM_ORDER; q++) {
        for (int k = 0; k < NUM_BINS; k++) {
            ct->dct_cos[q][k] = cosf((float)M_PI * (float)q * (float)k / (float)NUM_BINS);
        }
    }
}


// b. EXTRACTION TEMPS RÉEL (Uniquement multiplications et additions)

void extract_cepstral_envelope_fast(const CepstrumTable *ct,
                                    const float * restrict frame_mag,
                                    float * restrict env) {
    float log_mag[NUM_BINS];
    float cepstrum[CEPSTRUM_ORDER];

    // 1. Passage en échelle logarithmique
    for (int k = 0; k < NUM_BINS; k++) {
        log_mag[k] = logf(frame_mag[k] + 1e-6f);
    }

    // 2. DCT directe (Produit scalaire ligne par ligne -> très favorable au cache L1)
    float scale = 2.0f / (float)NUM_BINS;
    for (int q = 0; q < CEPSTRUM_ORDER; q++) {
        const float * restrict cos_row = ct->dct_cos[q];
        float sum = 0.0f;
        for (int k = 0; k < NUM_BINS; k++) {
            sum += log_mag[k] * cos_row[k];
        }
        cepstrum[q] = sum * scale;
    }
    cepstrum[0] *= 0.5f;

    // 3. Reconstruction de l'enveloppe lisse
    // On initialise avec le terme continu (q = 0, où cos(0) == 1.0f)
    for (int k = 0; k < NUM_BINS; k++) {
        env[k] = cepstrum[0];
    }

    // Accumulation par lignes (q = 1..31) pour garder un accès mémoire séquentiel
    for (int q = 1; q < CEPSTRUM_ORDER; q++) {
        const float * restrict cos_row = ct->dct_cos[q];
        float c = cepstrum[q];
        for (int k = 0; k < NUM_BINS; k++) {
            env[k] += c * cos_row[k];
        }
    }

    // 4. Retour en échelle linéaire
    for (int k = 0; k < NUM_BINS; k++) {
        env[k] = expf(env[k]);
    }
}

// ============================================================================
// 11. Live Pitch + Formant Shifter
// ============================================================================

#include <stdio.h>
#include <stdlib.h>
#include <stdbool.h>
#include <math.h>
#include <string.h>

typedef struct {
    float dct_cos[CEPSTRUM_ORDER][NUM_BINS];
} CepstrumTable;

void cepstrum_init(CepstrumTable *ct) {
    for (int q = 0; q < CEPSTRUM_ORDER; q++) {
        for (int k = 0; k < NUM_BINS; k++) {
            ct->dct_cos[q][k] = cosf((float)M_PI * (float)q * (float)k / (float)NUM_BINS);
        }
    }
}

void apply_cepstral_formants(const CepstrumTable *ct, float * restrict frame_mag,
                             float pitch_ratio, float formant_shift) {
    float log_mag[NUM_BINS];
    float cepstrum[CEPSTRUM_ORDER];
    float env[NUM_BINS];

    for (int k = 0; k < NUM_BINS; k++) log_mag[k] = logf(frame_mag[k] + 1e-6f);

    float scale = 2.0f / (float)NUM_BINS;
    for (int q = 0; q < CEPSTRUM_ORDER; q++) {
        const float * restrict row = ct->dct_cos[q];
        float sum = 0.0f;
        for (int k = 0; k < NUM_BINS; k++) sum += log_mag[k] * row[k];
        cepstrum[q] = sum * scale;
    }
    cepstrum[0] *= 0.5f;

    for (int k = 0; k < NUM_BINS; k++) env[k] = cepstrum[0];
    for (int q = 1; q < CEPSTRUM_ORDER; q++) {
        const float * restrict row = ct->dct_cos[q];
        float c = cepstrum[q];
        for (int k = 0; k < NUM_BINS; k++) env[k] += c * row[k];
    }
    for (int k = 0; k < NUM_BINS; k++) env[k] = expf(env[k]);

    // Compensation de l'enveloppe spectrale
    float total_ratio = pitch_ratio / formant_shift;
    for (int i = 1; i < NUM_BINS; i++) {
        float target_idx = (float)i * total_ratio;
        if (target_idx < (float)(NUM_BINS - 1)) {
            int i0 = (int)target_idx;
            float frac = target_idx - (float)i0;
            float target_env = env[i0] * (1.0f - frac) + env[i0 + 1] * frac;
            float gain = target_env / (env[i] + 1e-5f);
            if (gain > 8.0f) gain = 8.0f; // Limite +18 dB
            frame_mag[i] *= gain;
        } else {
            frame_mag[i] = 0.0f;
        }
    }
}


// A. PROCESSEUR LIVE PITCH + FORMANT SHIFTER COMPLET

typedef struct {
    EzFFT ez_in;               // Analyseur de l'entrée live
    EzFFT ez_out;              // Synthétiseur de sortie
    CepstrumTable cepstrum;    // Table DCT précalculée

    // Historique circulaire de 8 trames
    float mag_hist[LIVE_HISTORY][NUM_BINS];
    float orig_phase[LIVE_HISTORY][NUM_BINS];
    float dphase[LIVE_HISTORY][NUM_BINS];
    float prev_in_phase[NUM_BINS];

    // État du Vocodeur de Phase
    float frame_mag[NUM_BINS];
    float synth_phase[NUM_BINS];
    float avg_flux;
    int write_frame;           // Trame courante d'écriture (0..7)
    float read_delay;          // Retard de lecture glissant (en trames, ex: 1.0 .. 5.0)
    int cooldown;

    // Resampler Hermite de sortie
    float resample_ring[RESAMPLE_RING_SIZE];
    int res_write;
    double res_read;
} LivePitchShifter;

static inline float hermite_interp(float x0, float x1, float x2, float x3, float t) {
    float c0 = x1;
    float c1 = 0.5f * (x2 - x0);
    float c2 = x0 - 2.5f * x1 + 2.0f * x2 - 0.5f * x3;
    float c3 = 0.5f * (x3 - x0) + 1.5f * (x1 - x2);
    return ((c3 * t + c2) * t + c1) * t + c0;
}

void live_pitch_shifter_init(LivePitchShifter *lps) {
    memset(lps, 0, sizeof(LivePitchShifter));
    ez_fft_init(&lps->ez_in);
    ez_fft_init(&lps->ez_out);
    cepstrum_init(&lps->cepstrum);
    lps->read_delay = 2.0f; // Retard initial de sécurité (2 trames)
}

// Fonction temps réel : 1 sample en entrée -> 1 sample pitch-shifté en sortie
// - `semitones`     : -12.0f à +12.0f (0.0f = normal)
// - `formant_shift` : 0.7f à 1.4f (1.0f = voix naturelle préservée)
float live_pitch_shifter_process_sample(LivePitchShifter *lps, float input_sample,
                                        float semitones, float formant_shift) {
    // 1. ANALYSE EN TEMPS RÉEL DE L'ENTRÉE LIVE
    EzBus in_bus;
    ez_fft_encode(&lps->ez_in, input_sample, &in_bus);

    int k = in_bus.idx;
    int wf = lps->write_frame;
    float mag   = hypotf(in_bus.R, in_bus.I);
    float phase = atan2f(in_bus.I, in_bus.R);
    float dp = phase - lps->prev_in_phase[k];
    lps->prev_in_phase[k] = phase;
        while (dp >  (float)M_PI) dp -= 2.0f * (float)M_PI;
        while (dp < -(float)M_PI) dp += 2.0f * (float)M_PI;
    lps->mag_hist[wf][k]   = mag;
    lps->orig_phase[wf][k] = phase;
    lps->dphase[wf][k]     = dp;
    if (k == NUM_BINS - 1) {
        lps->write_frame = (lps->write_frame + 1) & (LIVE_HISTORY - 1);
    }
// 2. SYNTHÈSE ÉTIRÉE + RESAMPLING À LA VOLÉE
    float pitch_ratio   = powf(2.0f, semitones / 12.0f);
    float stretch_speed = 1.0f / pitch_ratio;
    while ((double)lps->res_write - lps->res_read < 4.0) {
    int out_k = lps->ez_out.cursor;
    // Calcul de la position de lecture dans l'historique circulaire
    float read_pos = (float)lps->write_frame - lps->read_delay;
    while (read_pos < 0.0f) read_pos += (float)LIVE_HISTORY;
    int f0 = ((int)read_pos) & (LIVE_HISTORY - 1);
    int f1 = (f0 + 1) & (LIVE_HISTORY - 1);
    float frac = read_pos - floorf(read_pos);
    // Interpolation des magnitudes
    lps->frame_mag[out_k] = lps->mag_hist[f0][out_k] * (1.0f - frac)
    + lps->mag_hist[f1][out_k] * frac;
    // En fin de trame de synthèse : Formants + Transitoires + Phase Locking
    if (out_k == NUM_BINS - 1) {
    // A. Préservation des formants (Cepstre)
    if (fabsf(semitones) > 0.01f || fabsf(formant_shift - 1.0f) > 0.01f) {
    apply_cepstral_formants(&lps->cepstrum, lps->frame_mag, pitch_ratio, formant_shift);
    }
    // B. Détection de transitoires (Spectral Flux)
    int prev_f = (f0 - 1 + LIVE_HISTORY) & (LIVE_HISTORY - 1);
    float flux = 0.0f;
    for (int i = 1; i < NUM_BINS; i++) {
    float diff = lps->mag_hist[f0][i] - lps->mag_hist[prev_f][i];
    if (diff > 0.0f) flux += diff;
    }
    bool is_transient = (flux > lps->avg_flux * 2.5f) && (flux > 10.0f) && (lps->cooldown == 0);
    lps->avg_flux = lps->avg_flux * 0.85f + flux * 0.15f;
    if (lps->cooldown > 0) lps->cooldown--;
    if (is_transient) {
    lps->cooldown = 3;
    for (int i = 0; i < NUM_BINS; i++) {
    lps->synth_phase[i] = lps->orig_phase[f0][i];
    }
    } else {
    // C. Phase Locking vertical
    int last_peak = 0;
    for (int i = 0; i < NUM_BINS; i++) {
        bool is_peak = (i == 0 || lps->frame_mag[i] >= lps->frame_mag[i - 1]) &&
            (i == NUM_BINS - 1 || lps->frame_mag[i] >= lps->frame_mag[i + 1]);
            if (is_peak) {
                last_peak = i;
                lps->synth_phase[i] += lps->dphase[f0][i];
            } else {
                float offset = lps->orig_phase[f0][i] - lps->orig_phase[f0][last_peak];
                lps->synth_phase[i] = lps->synth_phase[last_peak] + offset;
            }
    while (lps->synth_phase[i] >  (float)M_PI) lps->synth_phase[i] -= 2.0f * (float)M_PI;
    while (lps->synth_phase[i] < -(float)M_PI) lps->synth_phase[i] += 2.0f * (float)M_PI;
    }
    }
    // D. Glissement de la fenêtre temporelle live (maintient read_delay entre 1.0 et 5.0)
    lps->read_delay += (1.0f - stretch_speed);
    if (lps->read_delay < 1.0f) lps->read_delay += 3.0f; // Saut d'épissure sécurisé
    if (lps->read_delay > 5.0f) lps->read_delay -= 3.0f;
    }
    // Synthèse de l'échantillon étiré
        EzBus out_bus;
        out_bus.idx = out_k;
        out_bus.R   = lps->frame_mag[out_k] * cosf(lps->synth_phase[out_k]);
        out_bus.I   = lps->frame_mag[out_k] * sinf(lps->synth_phase[out_k]);
        float stretched_sample = ez_fft_decode(&lps->ez_out, out_bus);
        lps->resample_ring[lps->res_write & (RESAMPLE_RING_SIZE - 1)] = stretched_sample;
        lps->res_write++;
    }
    // 3. INTERPOLATION CUBIQUE DE SORTIE
        int idx1 = (int)lps->res_read;
        float frac = (float)(lps->res_read - (double)idx1);
        float s0 = lps->resample_ring[(idx1 - 1) & (RESAMPLE_RING_SIZE - 1)];
        float s1 = lps->resample_ring[(idx1)     & (RESAMPLE_RING_SIZE - 1)];
        float s2 = lps->resample_ring[(idx1 + 1) & (RESAMPLE_RING_SIZE - 1)];
        float s3 = lps->resample_ring[(idx1 + 2) & (RESAMPLE_RING_SIZE - 1)];
        float output_sample = hermite_interp(s0, s1, s2, s3, frac);
        lps->res_read += (double)pitch_ratio;
    return output_sample;
}

// ============================================================================
// 12. logf et expf par manipulation de bits flottants IEEE 754
// ============================================================================

// Dans apply_cepstral_formants, remplace simplement :
// • logf(frame_mag[k] + 1e-6f) \(\rightarrow \) fast_logf(frame_mag[k] + 1e-6f)
// • expf(env[k]) \(\rightarrow \) fast_expf(env[k])


#include <stdint.h>
#include <string.h>

// ============================================================================
// 1. LOGARITHME NATUREL RAPIDE : ln(x) pour x > 0
// ============================================================================
static inline float fast_logf(float x) {
    uint32_t bits;
    memcpy(&bits, &x, sizeof(bits)); // Zéro coût CPU, 100% conforme au standard C

    // Extraction de l'exposant et de la mantisse normalisée [0.0 .. 1.0)
    float exp = (float)((int32_t)(bits >> 23) - 127);
    uint32_t mant_bits = (bits & 0x007FFFFFu) | 0x3F800000u; // Force l'exposant à 0 -> [1.0 .. 2.0)

    float m;
    memcpy(&m, &mant_bits, sizeof(m));

    // Approximation quadratique de log2(1 + f) sur [1.0 .. 2.0)
    // log2(m) ≈ -0.344848 * m^2 + 2.024666 * m - 1.674878
    float log2_x = exp + (-0.344848f * m + 2.024666f) * m - 1.674878f;

    // Conversion log2(x) -> ln(x) en multipliant par ln(2) = 0.69314718f
    return log2_x * 0.69314718f;
}

// ============================================================================
// 2. EXPONENTIELLE RAPIDE : exp(x) (avec garde-fous anti-overflow/underflow)
// ============================================================================
static inline float fast_expf(float x) {
    // Sécurité contre les débordements d'exposant IEEE 754 (vital en audio !)
    if (x < -87.0f) return 0.0f;
    if (x >  88.0f) x = 88.0f;

    // Conversion base e -> base 2 : x * log2(e) = x * 1.44269504f
    float t = x * 1.44269504f;
    float fi = (t >= 0.0f) ? (float)((int32_t)t) : (float)((int32_t)t - 1);
    float f = t - fi; // Partie fractionnaire dans [0.0 .. 1.0)

    // Approximation quadratique de 2^f sur [0.0 .. 1.0) :
    // 2^f ≈ 1.0 + f * (0.6561 + f * 0.3439)
    float p = 1.0f + f * (0.6561f + f * 0.3439f);

    // Injection directe de la partie entière `fi` dans l'exposant IEEE 754
    uint32_t exp_bits = (uint32_t)((int32_t)fi + 127) << 23;
    float scale;
    memcpy(&scale, &exp_bits, sizeof(scale));

    return p * scale;
}

static inline float fast_mag(float r, float i) {
    return sqrtf(r * r + i * i);
}

static inline float fast_mag_nosqrt(float r, float i) {
    float x = fabsf(r);
    float y = fabsf(i);
    float max_v = (x > y) ? x : y;
    float min_v = (x > y) ? y : x;
    // Combinaison optimale de Robertson (erreur max 0.39%)
    float a = 0.96043387f * max_v + 0.39782473f * min_v;
    return (max_v > a) ? max_v : a;
}

#ifndef M_PI
#define M_PI 3.14159265358979323846f
#endif

static inline float fast_atan2f(float y, float x) {
    // Cas particulier origine (0, 0)
    if (x == 0.0f && y == 0.0f) return 0.0f;

    float abs_y = fabsf(y) + 1e-10f; // Évite toute division par zéro
    float r, angle;

    if (x >= 0.0f) {
        // Quadrants 1 et 4 (-PI/2 .. +PI/2)
        r = (x - abs_y) / (x + abs_y);
        angle = 0.1963f * r * r * r - 0.9817f * r + (float)(M_PI * 0.25);
    } else {
        // Quadrants 2 et 3 (+PI/2 .. +PI ou -PI .. -PI/2)
        r = (x + abs_y) / (abs_y - x);
        angle = 0.1963f * r * r * r - 0.9817f * r + (float)(M_PI * 0.75);
    }

    return (y < 0.0f) ? -angle : angle;
}

// Approximation rapide de sin(x) pour x dans [-PI, PI]
static inline float fast_sinf(float x) {
    // Formule parabolique de Bhaskara / Nick (zéro trigonométrie)
    const float B =  4.0f / (float)M_PI;
    const float C = -4.0f / ((float)M_PI * (float)M_PI);
    const float P =  0.225f;

    float y = B * x + C * x * fabsf(x);
    return P * (y * fabsf(y) - y) + y;
}

static inline float fast_cosf(float x) {
    // cos(x) = sin(x + PI/2) avec repliement dans [-PI, PI]
    x += (float)(M_PI * 0.5);
    if (x > (float)M_PI) x -= 2.0f * (float)M_PI;
    return fast_sinf(x);
}

#define ACOS_TABLE_SIZE 4096
static float acos_table[ACOS_TABLE_SIZE + 1];

// À l'initialisation :
void init_acos_table(void) {
    for (int i = 0; i <= ACOS_TABLE_SIZE; i++) {
        float x = -1.0f + 2.0f * (float)i / (float)ACOS_TABLE_SIZE;
        acos_table[i] = acosf(x); // [PI .. 0]
    }
}

// En temps réel (une fois `mag` calculé) :
static inline float fast_phase_table(float r, float i, float mag) {
    if (mag < 1e-10f) return 0.0f;
    float cos_theta = r / mag; // Déjà dans [-1.0 .. +1.0] !

    // Conversion [-1.0 .. +1.0] -> index [0 .. 4096]
    int idx = (int)((cos_theta + 1.0f) * 0.5f * (float)ACOS_TABLE_SIZE);
    if (idx < 0) idx = 0;
    if (idx > ACOS_TABLE_SIZE) idx = ACOS_TABLE_SIZE;

    float angle = acos_table[idx];
    return (i < 0.0f) ? -angle : angle; // Signe donné par I
}



*/