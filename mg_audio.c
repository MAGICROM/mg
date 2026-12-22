#define STB_VORBIS_HEADER_ONLY
#include "stb_vorbis.c" // Ton chemin vers stb_vorbis.c

#define MINIAUDIO_IMPLEMENTATION
#include "miniaudio.h"

// À la toute fin du fichier, on compile l'implémentation de stb_vorbis
#undef STB_VORBIS_HEADER_ONLY
#include "stb_vorbis.c"