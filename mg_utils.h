#ifndef MG_UTILS_H
#define MG_UTILS_H

#include <stdlib.h>
#include <stdint.h>

/* =========================================================================
 * UTIL. VECTEUR + STACK sur Type
 * ========================================================================= */

 // Déclare un type de vecteur pour n'importe quelle struct T
#define VEC_DEF(Type, VecName) \
    typedef struct {           \
        Type  *data;           \
        size_t count;          \
        size_t capacity;       \
    } VecName

// Ajoute un élément (alloue/double la capacité automatiquement)
#define vec_push(v, item) do {                                                \
    if ((v)->count >= (v)->capacity) {                                        \
        (v)->capacity = (v)->capacity ? (v)->capacity * 2 : 32;               \
        (v)->data = realloc((v)->data, (v)->capacity * sizeof(*(v)->data));   \
    }                                                                         \
    (v)->data[(v)->count++] = (item);                                         \
} while (0)

#define vec_pop(v, item) do {                                                   \
    if ((v)->count > 0) {                                                       \
        (item) = (v)->data[--(v)->count];                                       \
        break;                                                                  \
    }                                                                           \
} while (0)

// Libère la mémoire
#define vec_free(v) do { \
    free((v)->data);     \
    (v)->data = NULL;    \
    (v)->count = 0;      \
    (v)->capacity = 0;   \
} while (0)

//Reserve size element pour le vecteur
#define vec_reserve(v, size) do {                       \
    if((v)->data)free((v)->data);                       \
    (v)->data = malloc(size * sizeof(*(v)->data));      \
    (v)->count = size;             \
    if ((v)->data) {            \
    (v)->capacity = size;}      \
} while (0)

//Ajoute size element au début du vecteur qui sont mis à zéro
#define vec_front_add(v, size) do {                                                              \
    void* temp = malloc((v)->capacity * sizeof(*(v)->data) + size * sizeof(*(v)->data));         \
    if (temp){memset(temp,0,(v)->capacity * sizeof(*(v)->data) + size * sizeof(*(v)->data));     \
    memcpy(temp+size * sizeof(*(v)->data),(v)->data,(v)->capacity*sizeof(*(v)->data));           \
    (v)->capacity+=size;(v)->count+=size;free((v)->data);(v)->data = temp;}                      \
} while (0)

//Ajoute size element à la fin du vecteur qui sont mis à zéro
#define vec_back_add(v, size) do {                                                               \
    void* temp = malloc((v)->capacity * sizeof(*(v)->data) + size * sizeof(*(v)->data));         \
    if (temp){memset(temp,0,(v)->capacity * sizeof(*(v)->data) + size * sizeof(*(v)->data));     \
    memcpy(temp,(v)->data,(v)->capacity*sizeof(*(v)->data));                                     \
    (v)->capacity+=size;free((v)->data);(v)->data = temp;}                                       \
} while (0)


#endif //MG_UTILS_H