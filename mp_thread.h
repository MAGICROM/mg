#pragma once
#include <stdbool.h>
#include <stdlib.h>

// Signature unifiée de la fonction exécutée par un thread : void ma_fonction(void *arg)
typedef void (*mp_thread_fn)(void *arg);

#if defined(_WIN32)
    #define WIN32_LEAN_AND_MEAN
    #include <windows.h>
    #include <process.h> // Pour _beginthreadex (plus sûr que CreateThread avec la libc C)

    typedef HANDLE             mp_thread_t;
    typedef CRITICAL_SECTION   mp_mutex_t;
    typedef CONDITION_VARIABLE mp_cond_t;

    // Petit adaptateur interne car Windows attend "unsigned __stdcall fn(void*)"
    typedef struct { mp_thread_fn fn; void *arg; } mp_thread_wrap_t;
    static unsigned __stdcall mp_win32_trampoline(void *p) {
        mp_thread_wrap_t w = *(mp_thread_wrap_t *)p;
        free(p);
        w.fn(w.arg);
        return 0;
    }

    static inline bool mp_thread_create(mp_thread_t *t, mp_thread_fn fn, void *arg) {
        mp_thread_wrap_t *w = (mp_thread_wrap_t *)malloc(sizeof(mp_thread_wrap_t));
        if (!w) return false;
        w->fn = fn; w->arg = arg;
        uintptr_t h = _beginthreadex(NULL, 0, mp_win32_trampoline, w, 0, NULL);
        if (h == 0) { free(w); return false; }
        *t = (HANDLE)h;
        return true;
    }

    static inline void mp_thread_join(mp_thread_t t) {
        WaitForSingleObject(t, INFINITE);
        CloseHandle(t); // Libère le handle Windows automatiquement
    }

    static inline void mp_mutex_init(mp_mutex_t *m)    { InitializeCriticalSection(m); }
    static inline void mp_mutex_lock(mp_mutex_t *m)    { EnterCriticalSection(m); }
    static inline void mp_mutex_unlock(mp_mutex_t *m)  { LeaveCriticalSection(m); }
    static inline void mp_mutex_destroy(mp_mutex_t *m) { DeleteCriticalSection(m); }

    static inline void mp_cond_init(mp_cond_t *c)                    { InitializeConditionVariable(c); }
    static inline void mp_cond_wait(mp_cond_t *c, mp_mutex_t *m)     { SleepConditionVariableCS(c, m, INFINITE); }
    static inline void mp_cond_signal(mp_cond_t *c)                  { WakeConditionVariable(c); }
    static inline void mp_cond_destroy(mp_cond_t *c)                 { (void)c; }

    static inline void mp_sleep_ms(DWORD ms) {
    Sleep(ms);
}

#else
    #include <pthread.h>

    typedef pthread_t       mp_thread_t;
    typedef pthread_mutex_t mp_mutex_t;
    typedef pthread_cond_t  mp_cond_t;

    // Petit adaptateur interne car POSIX attend "void* fn(void*)"
    typedef struct { mp_thread_fn fn; void *arg; } mp_thread_wrap_t;
    static void *mp_posix_trampoline(void *p) {
        mp_thread_wrap_t w = *(mp_thread_wrap_t *)p;
        free(p);
        w.fn(w.arg);
        return NULL;
    }

    static inline bool mp_thread_create(mp_thread_t *t, mp_thread_fn fn, void *arg) {
        mp_thread_wrap_t *w = (mp_thread_wrap_t *)malloc(sizeof(mp_thread_wrap_t));
        if (!w) return false;
        w->fn = fn; w->arg = arg;
        if (pthread_create(t, NULL, mp_posix_trampoline, w) != 0) { free(w); return false; }
        return true;
    }

    static inline void mp_thread_join(mp_thread_t t) {
        pthread_join(t, NULL);
    }

    static inline void mp_mutex_init(mp_mutex_t *m)    { pthread_mutex_init(m, NULL); }
    static inline void mp_mutex_lock(mp_mutex_t *m)    { pthread_mutex_lock(m); }
    static inline void mp_mutex_unlock(mp_mutex_t *m)  { pthread_mutex_unlock(m); }
    static inline void mp_mutex_destroy(mp_mutex_t *m) { pthread_mutex_destroy(m); }

    static inline void mp_cond_init(mp_cond_t *c)                    { pthread_cond_init(c, NULL); }
    static inline void mp_cond_wait(mp_cond_t *c, mp_mutex_t *m)     { pthread_cond_wait(c, m); }
    static inline void mp_cond_signal(mp_cond_t *c)                  { pthread_cond_signal(c); }
    static inline void mp_cond_destroy(mp_cond_t *c)                 { pthread_cond_destroy(c); }

    static inline void mp_sleep_ms(uint32_t ms) {
    struct timespec ts;
    ts.tv_sec = ms / 1000;
    ts.tv_nsec = (ms % 1000) * 1000000L;
    nanosleep(&ts, NULL);
}
#endif

/*
void vm_thread_entry(void *arg) {
    VIRTUAL_MACHINE *vm = (VIRTUAL_MACHINE *)arg;
    vm_run_loop(vm);
}

int main(void) {
    VIRTUAL_MACHINE vm = {0};
    mp_mutex_init(&vm.sleep_mtx);
    mp_cond_init(&vm.sleep_cnd);

    // 1. Lancer la VM dans son propre thread
    mp_thread_t cpu_thread;
    mp_thread_create(&cpu_thread, vm_thread_entry, &vm);

    // 2. Depuis le thread principal (ou un thread Timer/Périphérique), envoyer une IRQ :
    vm_raise_irq(&vm, 1);

    // 3. Arrêter proprement et attendre la fin du thread VM
    vm.halted = true;
    mp_mutex_lock(&vm.sleep_mtx);
    mp_cond_signal(&vm.sleep_cnd); // Réveille la VM si elle était en HLT/WFI
    mp_mutex_unlock(&vm.sleep_mtx);

    mp_thread_join(cpu_thread);
    mp_mutex_destroy(&vm.sleep_mtx);
    mp_cond_destroy(&vm.sleep_cnd);
    return 0;
}*/