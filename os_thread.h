#pragma once
#include <stdbool.h>
#include <stdlib.h>

// Signature unifiée de la fonction exécutée par un thread : void ma_fonction(void *arg)
typedef void (*os_thread_fn)(void *arg);

#if defined(_WIN32)
    #define WIN32_LEAN_AND_MEAN
    #include <windows.h>
    #include <process.h> // Pour _beginthreadex (plus sûr que CreateThread avec la libc C)

    typedef HANDLE             os_thread_t;
    typedef CRITICAL_SECTION   os_mutex_t;
    typedef CONDITION_VARIABLE os_cond_t;

    // Petit adaptateur interne car Windows attend "unsigned __stdcall fn(void*)"
    typedef struct { os_thread_fn fn; void *arg; } os_thread_wrap_t;
    static unsigned __stdcall os_win32_trampoline(void *p) {
        os_thread_wrap_t w = *(os_thread_wrap_t *)p;
        free(p);
        w.fn(w.arg);
        return 0;
    }

    static inline bool os_thread_create(os_thread_t *t, os_thread_fn fn, void *arg) {
        os_thread_wrap_t *w = (os_thread_wrap_t *)malloc(sizeof(os_thread_wrap_t));
        if (!w) return false;
        w->fn = fn; w->arg = arg;
        uintptr_t h = _beginthreadex(NULL, 0, os_win32_trampoline, w, 0, NULL);
        if (h == 0) { free(w); return false; }
        *t = (HANDLE)h;
        return true;
    }

    static inline void os_thread_join(os_thread_t t) {
        WaitForSingleObject(t, INFINITE);
        CloseHandle(t); // Libère le handle Windows automatiquement
    }

    static inline void os_mutex_init(os_mutex_t *m)    { InitializeCriticalSection(m); }
    static inline void os_mutex_lock(os_mutex_t *m)    { EnterCriticalSection(m); }
    static inline void os_mutex_unlock(os_mutex_t *m)  { LeaveCriticalSection(m); }
    static inline void os_mutex_destroy(os_mutex_t *m) { DeleteCriticalSection(m); }

    static inline void os_cond_init(os_cond_t *c)                    { InitializeConditionVariable(c); }
    static inline void os_cond_wait(os_cond_t *c, os_mutex_t *m)     { SleepConditionVariableCS(c, m, INFINITE); }
    static inline void os_cond_signal(os_cond_t *c)                  { WakeConditionVariable(c); }
    static inline void os_cond_destroy(os_cond_t *c)                 { (void)c; }

#else
    #include <pthread.h>

    typedef pthread_t       os_thread_t;
    typedef pthread_mutex_t os_mutex_t;
    typedef pthread_cond_t  os_cond_t;

    // Petit adaptateur interne car POSIX attend "void* fn(void*)"
    typedef struct { os_thread_fn fn; void *arg; } os_thread_wrap_t;
    static void *os_posix_trampoline(void *p) {
        os_thread_wrap_t w = *(os_thread_wrap_t *)p;
        free(p);
        w.fn(w.arg);
        return NULL;
    }

    static inline bool os_thread_create(os_thread_t *t, os_thread_fn fn, void *arg) {
        os_thread_wrap_t *w = (os_thread_wrap_t *)malloc(sizeof(os_thread_wrap_t));
        if (!w) return false;
        w->fn = fn; w->arg = arg;
        if (pthread_create(t, NULL, os_posix_trampoline, w) != 0) { free(w); return false; }
        return true;
    }

    static inline void os_thread_join(os_thread_t t) {
        pthread_join(t, NULL);
    }

    static inline void os_mutex_init(os_mutex_t *m)    { pthread_mutex_init(m, NULL); }
    static inline void os_mutex_lock(os_mutex_t *m)    { pthread_mutex_lock(m); }
    static inline void os_mutex_unlock(os_mutex_t *m)  { pthread_mutex_unlock(m); }
    static inline void os_mutex_destroy(os_mutex_t *m) { pthread_mutex_destroy(m); }

    static inline void os_cond_init(os_cond_t *c)                    { pthread_cond_init(c, NULL); }
    static inline void os_cond_wait(os_cond_t *c, os_mutex_t *m)     { pthread_cond_wait(c, m); }
    static inline void os_cond_signal(os_cond_t *c)                  { pthread_cond_signal(c); }
    static inline void os_cond_destroy(os_cond_t *c)                 { pthread_cond_destroy(c); }
#endif

/*
void vm_thread_entry(void *arg) {
    VIRTUAL_MACHINE *vm = (VIRTUAL_MACHINE *)arg;
    vm_run_loop(vm);
}

int main(void) {
    VIRTUAL_MACHINE vm = {0};
    os_mutex_init(&vm.sleep_mtx);
    os_cond_init(&vm.sleep_cnd);

    // 1. Lancer la VM dans son propre thread
    os_thread_t cpu_thread;
    os_thread_create(&cpu_thread, vm_thread_entry, &vm);

    // 2. Depuis le thread principal (ou un thread Timer/Périphérique), envoyer une IRQ :
    vm_raise_irq(&vm, 1);

    // 3. Arrêter proprement et attendre la fin du thread VM
    vm.halted = true;
    os_mutex_lock(&vm.sleep_mtx);
    os_cond_signal(&vm.sleep_cnd); // Réveille la VM si elle était en HLT/WFI
    os_mutex_unlock(&vm.sleep_mtx);

    os_thread_join(cpu_thread);
    os_mutex_destroy(&vm.sleep_mtx);
    os_cond_destroy(&vm.sleep_cnd);
    return 0;
}*/