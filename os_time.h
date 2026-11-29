#pragma once
#include <stdint.h>

#if defined(_WIN32)
    #define WIN32_LEAN_AND_MEAN
    #include <windows.h>

    // Renvoie un temps monotone en nanosecondes (précision < 100 ns)
    static inline uint64_t os_time_ns(void) {
        static LARGE_INTEGER freq = {0};
        if (freq.QuadPart == 0) {
            QueryPerformanceFrequency(&freq);
        }
        LARGE_INTEGER counter;
        QueryPerformanceCounter(&counter);
        
        // Calcul sans débordement (overflow) même après des années d'exécution
        uint64_t sec  = (uint64_t)(counter.QuadPart / freq.QuadPart);
        uint64_t rem  = (uint64_t)(counter.QuadPart % freq.QuadPart);
        return (sec * 1000000000ULL) + ((rem * 1000000000ULL) / (uint64_t)freq.QuadPart);
    }

    // Pause en millisecondes (sans bloquer à 100% le CPU)
    static inline void os_sleep_ms(uint32_t ms) {
        Sleep(ms);
    }

#else
    #define _POSIX_C_SOURCE 199309L
    #include <time.h>

    // Renvoie un temps monotone en nanosecondes
    static inline uint64_t os_time_ns(void) {
        struct timespec ts;
        clock_gettime(CLOCK_MONOTONIC, &ts);
        return ((uint64_t)ts.tv_sec * 1000000000ULL) + (uint64_t)ts.tv_nsec;
    }

    // Pause en millisecondes
    static inline void os_sleep_ms(uint32_t ms) {
        struct timespec ts;
        ts.tv_sec  = ms / 1000;
        ts.tv_nsec = (ms % 1000) * 1000000L;
        nanosleep(&ts, NULL);
    }
#endif
