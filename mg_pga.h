#ifndef MG_PGA_H
#define MG_PGA_H

#include <stdbool.h>
#include <math.h>
#include <string.h>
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
    
} mg_pga_camera;

// --- OPÉRATIONS FONDAMENTALES PGA ---

static inline mg_pga_motor mg_pga_identity(void) {
    mg_pga_motor m = {0};
    m.s = 1.0f;
    return m;
}

// Produit géométrique exact dans l'algèbre R_{3,0,1} (e1^2=e2^2=e3^2=1, e0^2=0)
static inline mg_pga_motor mg_pga_mul(mg_pga_motor a, mg_pga_motor b) {
    mg_pga_motor r;

    r.s   = a.s * b.s   - a.e23 * b.e23 - a.e31 * b.e31 - a.e12 * b.e12;
    r.e23 = a.s * b.e23 + a.e23 * b.s   - a.e31 * b.e12 + a.e12 * b.e31;
    r.e31 = a.s * b.e31 + a.e23 * b.e12 + a.e31 * b.s   - a.e12 * b.e23;
    r.e12 = a.s * b.e12 - a.e23 * b.e31 + a.e31 * b.e23 + a.e12 * b.s;

    r.e01 = a.s * b.e01 + a.e01 * b.s   + a.e31 * b.e03 - a.e03 * b.e31
          - a.e12 * b.e02 + a.e02 * b.e12 - a.e23 * b.e0123 - a.e0123 * b.e23;

    r.e02 = a.s * b.e02 + a.e02 * b.s   + a.e12 * b.e01 - a.e01 * b.e12
          - a.e23 * b.e03 + a.e03 * b.e23 - a.e31 * b.e0123 - a.e0123 * b.e31;

    r.e03 = a.s * b.e03 + a.e03 * b.s   + a.e23 * b.e02 - a.e02 * b.e23
          - a.e31 * b.e01 + a.e01 * b.e31 - a.e12 * b.e0123 - a.e0123 * b.e12;

    r.e0123 = a.s * b.e0123 + a.e0123 * b.s
            + a.e23 * b.e01 + a.e01 * b.e23
            + a.e31 * b.e02 + a.e02 * b.e31
            + a.e12 * b.e03 + a.e03 * b.e12;

    return r;
}

static inline mg_pga_motor mg_pga_reverse(mg_pga_motor m) {
    mg_pga_motor r = {
        .s     =  m.s,
        .e23   = -m.e23,
        .e31   = -m.e31,
        .e12   = -m.e12,
        .e01   = -m.e01,
        .e02   = -m.e02,
        .e03   = -m.e03,
        .e0123 =  m.e0123
    };
    return r;
}

static inline mg_pga_motor mg_pga_normalize(mg_pga_motor m) {
    float normSq = m.s * m.s + m.e23 * m.e23 + m.e31 * m.e31 + m.e12 * m.e12;
    if (!(normSq > 1e-12f)) {
        return mg_pga_identity();
    }
    float invNorm = 1.0f / sqrtf(normSq);

    mg_pga_motor r;
    r.s     = m.s     * invNorm;
    r.e23   = m.e23   * invNorm;
    r.e31   = m.e31   * invNorm;
    r.e12   = m.e12   * invNorm;
    r.e01   = m.e01   * invNorm;
    r.e02   = m.e02   * invNorm;
    r.e03   = m.e03   * invNorm;
    r.e0123 = m.e0123 * invNorm;

    // Orthogonalise la partie idéale par rapport au rotor (M * ~M = 1)
    float dot = r.s * r.e0123 - r.e23 * r.e01 - r.e31 * r.e02 - r.e12 * r.e03;
    r.e01   += dot * r.e23;
    r.e02   += dot * r.e31;
    r.e03   += dot * r.e12;
    r.e0123 -= dot * r.s;
    return r;
}

static inline mg_pga_motor mg_pga_blend(mg_pga_motor a, mg_pga_motor b, float t) {
    float d = a.s * b.s + a.e23 * b.e23 + a.e31 * b.e31 + a.e12 * b.e12;
    float sign = (d >= 0.0f) ? 1.0f : -1.0f;
    float s0 = 1.0f - t;
    float s1 = t * sign;

    mg_pga_motor r = {
        .s     = s0 * a.s     + s1 * b.s,
        .e23   = s0 * a.e23   + s1 * b.e23,
        .e31   = s0 * a.e31   + s1 * b.e31,
        .e12   = s0 * a.e12   + s1 * b.e12,
        .e01   = s0 * a.e01   + s1 * b.e01,
        .e02   = s0 * a.e02   + s1 * b.e02,
        .e03   = s0 * a.e03   + s1 * b.e03,
        .e0123 = s0 * a.e0123 + s1 * b.e0123
    };
    return mg_pga_normalize(r);
}

static inline mg_pga_motor mg_pga_rotor(float angleRad, float ax, float ay, float az) {
    float len = sqrtf(ax * ax + ay * ay + az * az);
    if (!(len > 1e-8f)) {
        return mg_pga_identity();
    }
    float half = angleRad * 0.5f;
    float s = sinf(half) / len;
    mg_pga_motor r = {0};
    r.s   = cosf(half);
    r.e23 = -ax * s;
    r.e31 = -ay * s;
    r.e12 = -az * s;
    return r;
}

static inline mg_pga_motor mg_pga_translator(float dx, float dy, float dz) {
    mg_pga_motor r = mg_pga_identity();
    r.e01 = -0.5f * dx;
    r.e02 = -0.5f * dy;
    r.e03 = -0.5f * dz;
    return r;
}

static inline void mg_pga_motor_to_mat4(mg_pga_motor m, float outMat[16]) {
    float s = m.s, x = -m.e23, y = -m.e31, z = -m.e12;
    float xx = x * x, yy = y * y, zz = z * z;
    float xy = x * y, xz = x * z, yz = y * z;
    float sx = s * x, sy = s * y, sz = s * z;

    memset(outMat, 0, 16 * sizeof(float));
    outMat[0]  = 1.0f - 2.0f * (yy + zz);
    outMat[1]  = 2.0f * (xy + sz);
    outMat[2]  = 2.0f * (xz - sy);

    outMat[4]  = 2.0f * (xy - sz);
    outMat[5]  = 1.0f - 2.0f * (xx + zz);
    outMat[6]  = 2.0f * (yz + sx);

    outMat[8]  = 2.0f * (xz + sy);
    outMat[9]  = 2.0f * (yz - sx);
    outMat[10] = 1.0f - 2.0f * (xx + yy);

    // Extraction de la translation t = -2 * (R_part * ~Ideal_part)
    // Extraction exacte de la translation issue du produit sandwich M * P * ~M
    float tx = -2.0f * (m.s * m.e01 + m.e23 * m.e0123 - m.e31 * m.e03 + m.e12 * m.e02);
    float ty = -2.0f * (m.s * m.e02 + m.e31 * m.e0123 - m.e12 * m.e01 + m.e23 * m.e03);
    float tz = -2.0f * (m.s * m.e03 + m.e12 * m.e0123 - m.e23 * m.e02 + m.e31 * m.e01);

    outMat[12] = tx;
    outMat[13] = ty;
    outMat[14] = tz;
    outMat[15] = 1.0f;
}

static inline void mg_pga_camera_init(mg_pga_camera* cam, float x, float y, float z) {
    memset(cam, 0, sizeof(mg_pga_camera));
    cam->pos[0] = x;
    cam->pos[1] = y;
    cam->pos[2] = z;
    cam->moveSpeed = 3.0f;
    cam->motor = mg_pga_translator(x, y, z);
}

static inline void mg_pga_camera_update(
    mg_pga_camera* cam,
    float forward, float right, float up,
    float deltaYaw, 
    float deltaPitch,
    float zoom, 
    float dt) {
    cam->yaw   += deltaYaw;
    cam->pitch += deltaPitch;

    const float maxPitch = 1.55f;
    if (cam->pitch >  maxPitch) cam->pitch =  maxPitch;
    if (cam->pitch < -maxPitch) cam->pitch = -maxPitch;

    mg_pga_motor rYaw   = mg_pga_rotor(cam->yaw,   0.0f, 1.0f, 0.0f);
    mg_pga_motor rPitch = mg_pga_rotor(cam->pitch, 1.0f, 0.0f, 0.0f);
    mg_pga_motor rot    = mg_pga_mul(rYaw, rPitch);

    float rotMat[16];
    mg_pga_motor_to_mat4(rot, rotMat);
    float rightVec[3]   = {  rotMat[0],  rotMat[1],  rotMat[2] };
    float upVec[3]      = {  rotMat[4],  rotMat[5],  rotMat[6] };
    float forwardVec[3] = {  rotMat[8],  rotMat[9],  rotMat[10] };

    mg_pga_motor rot2 = mg_pga_mul(mg_pga_translator(0, 0, zoom),rot);

    float dist = cam->moveSpeed * dt;
    cam->pos[0] += (forwardVec[0] * forward + rightVec[0] * right + upVec[0] * up) * dist;
    cam->pos[1] += (forwardVec[1] * forward + rightVec[1] * right + upVec[1] * up) * dist;  
    cam->pos[2] += (forwardVec[2] * forward + rightVec[2] * right + upVec[2] * up) * dist;

    mg_pga_motor trans = mg_pga_translator(cam->pos[0], cam->pos[1], cam->pos[2]);
    cam->motor = mg_pga_normalize(mg_pga_mul(rot2, trans));
}

static inline void mg_pga_camera_get_view(const mg_pga_camera* cam, float outView[16]) {
    mg_pga_motor viewMotor = mg_pga_reverse(cam->motor);
    mg_pga_motor_to_mat4(viewMotor, outView);
}

static inline void mg_pga_camera_orbit(
    mg_pga_camera* cam,
    float deltaYaw, float deltaPitch,
    float zoomDelta,
    float panRight, float panUp
) {
    cam->yaw   += deltaYaw;
    cam->pitch += deltaPitch;

    const float maxPitch = 1.55f;
    if (cam->pitch >  maxPitch) cam->pitch =  maxPitch;
    if (cam->pitch < -maxPitch) cam->pitch = -maxPitch;

    // Zoom exponentiel doux (avec garde-fous min/max sans chevron ouvrant)
    cam->distance *= expf(-zoomDelta * 0.12f);
    if (!(cam->distance > 0.25f)) cam->distance = 0.25f;
    if (cam->distance > 100.0f)   cam->distance = 100.0f;

    // Rotor d'orientation : R = RotorY(yaw) * RotorX(pitch)
    mg_pga_motor rYaw   = mg_pga_rotor(cam->yaw,   0.0f, 1.0f, 0.0f);
    mg_pga_motor rPitch = mg_pga_rotor(cam->pitch, 1.0f, 0.0f, 0.0f);
    mg_pga_motor rot    = mg_pga_mul(rYaw, rPitch);

    // Panoramique optionnel de la cible dans le plan de l'écran (Shift + clic droit)
    if (panRight != 0.0f || panUp != 0.0f) {
        float rotMat[16];
        mg_pga_motor_to_mat4(rot, rotMat);
        float panScale = cam->distance * 0.002f;
        for (int i = 0; i < 3; i++) {
            cam->target[i] += (-rotMat[0 + i] * panRight + rotMat[4 + i] * panUp) * panScale;
        }
    }

    // Composition PGA pure : M = T(target) * R * T(0, 0, distance)
    mg_pga_motor tTarget = mg_pga_translator(cam->target[0], cam->target[1], cam->target[2]);
    mg_pga_motor tOffset = mg_pga_translator(0.0f, 0.0f, cam->distance);
    cam->motor = mg_pga_normalize(mg_pga_mul(mg_pga_mul(tTarget, rot), tOffset));

    // Synchronise cam->pos pour le passage éventuel en mode Free-Cam
    float mat[16];
    mg_pga_motor_to_mat4(cam->motor, mat);
    cam->pos[0] = mat[12];
    cam->pos[1] = mat[13];
    cam->pos[2] = mat[14];
}

// --- CAMÉRA PGA ---

static inline float mg_vec3_len(float in[3])
{
    return sqrtf(in[0] * in[0] + in[1] * in[1] + in[2] * in[2]);
}

static inline float mg_vec3_norm_len(float out[3],float in[3])
{
    float norm = sqrtf(in[0] * in[0] + in[1] * in[1] + in[2] * in[2]);
    float mul = 1.0f / norm;
    out[0] = in[0] * mul;
    out[1] = in[1] * mul;
    out[2] = in[2] * mul;
    return norm;
}

static inline float mg_vec3_rot_xy(float out[3],float in[3], float a)
{
    float c = cosf(a), s = sinf(a);
    float norm = sqrtf(in[0] * in[0] + in[1] * in[1] + in[2] * in[2]);
    float mul = 1.0f / norm;
    out[0] = in[0] * c + in[1] * s;
    out[1] = in[0] * -s + in[1] * c;
    out[2] = in[2];
    return norm;
}

#ifdef __cplusplus
}
#endif

#endif // MG_PGA_H
