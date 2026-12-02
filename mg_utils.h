/* =========================================================================
 * A. VECTEUR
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

// Libère la mémoire
#define vec_free(v) do { \
    free((v)->data);     \
    (v)->data = NULL;    \
    (v)->count = 0;      \
    (v)->capacity = 0;   \
} while (0)
