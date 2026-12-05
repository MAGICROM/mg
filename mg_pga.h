#ifndef MG_PGA_H
#define MG_PGA_H

#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

// Moteur PGA 3D (R_{3,0,1}) - 8 composantes (Even subalgebra)
// Représente simultanément une rotation (Rotor) et une translation (Translator)
typedef struct {
    float s;      // 1      (Scalaire)
    float e23;    // e23    (Bivecteur euclidien X)
    float e31;    // e31    (Bivecteur euclidien Y)
    float e12;    // e12    (Bivecteur euclidien Z)
    float e01;    // e01    (Bivecteur idéal / translation X)
    float e02;    // e02    (Bivecteur idéal / translation Y)
    float e03;    // e03    (Bivecteur idéal / translation Z)
    float e0123;  // e0123  (Pseudoscalaire / pas de vis)
} mg_pga_motor;

typedef struct {
    mg_pga_motor motor;  // Pose complète de la caméra dans le monde
    float yaw;
    float pitch;
    float pos[3];        // Position monde calculée
    float target[3];     // Point cible en mode Orbite
    float distance;      // Rayon d'orbite autour de target
    float moveSpeed;
    float lookSpeed;
} mg_pga_camera;

// Mode Orbite PGA autour de cam->target : M = T(target) * R(yaw, pitch) * T(0, 0, distance)
void mg_pga_camera_orbit(
    mg_pga_camera* cam,
    float deltaYaw, float deltaPitch,
    float zoomDelta,
    float panRight, float panUp
);

// --- OPÉRATIONS FONDAMENTALES PGA ---

mg_pga_motor mg_pga_identity(void);

// Produit géométrique de deux moteurs : M = A * B (compose les transformations)
mg_pga_motor mg_pga_mul(mg_pga_motor a, mg_pga_motor b);

// Réversion (~M) : inverse un moteur unitaire (pour passer de World -> View !)
mg_pga_motor mg_pga_reverse(mg_pga_motor m);

// Normalisation d'un moteur (ramène la partie euclidienne et idéale sur la variété unitaire)
mg_pga_motor mg_pga_normalize(mg_pga_motor m);

// Mélange linéaire normalisé (NLERP / Screw linear approximation ultra-rapide)
mg_pga_motor mg_pga_blend(mg_pga_motor a, mg_pga_motor b, float t);

// Constructeurs de moteurs élémentaires
mg_pga_motor mg_pga_rotor(float angleRad, float ax, float ay, float az);
mg_pga_motor mg_pga_translator(float dx, float dy, float dz);

// --- CAMÉRA PGA ---

void mg_pga_camera_init(mg_pga_camera* cam, float x, float y, float z);

// Met à jour le moteur de la caméra (déplacements locaux + rotation souris)
void mg_pga_camera_update(
    mg_pga_camera* cam,
    float forward, float right, float up, // Entrées clavier [-1 .. 1]
    float deltaYaw, float deltaPitch,     // Mouvement souris (radians)
    float dt
);

// Convertit l'inverse du Moteur (~M) en matrice View 4x4 column-major pour Vulkan
void mg_pga_camera_get_view(const mg_pga_camera* cam, float outView[16]);

// Bonus : Convertit n'importe quel moteur (ex: ton cube 3D !) en matrice Model 4x4
void mg_pga_motor_to_mat4(mg_pga_motor m, float outMat[16]);

#ifdef __cplusplus
}
#endif

#endif // MG_PGA_H
