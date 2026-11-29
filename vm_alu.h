#pragma once
#include <stdint.h>

// =========================================================================
// 1. MASQUES ET UTILITAIRES DE TAILLE (1, 2, 4 ou 8 octets)
// =========================================================================

static inline uint64_t alu_size_mask(uint8_t size) {
    if (size == 0 || size > 8) return 0;
    return (size == 8) ? UINT64_MAX : ((1ULL << (size * 8)) - 1);
}

static inline uint64_t alu_sign_mask(uint8_t size) {
    if (size == 0 || size > 8) return 0;
    return 1ULL << ((size * 8) - 1);
}

// =========================================================================
// 2. MANIPULATION DE BITS PORTABLE (De Bruijn & SWAR, sans branchement)
// =========================================================================

// Count Trailing Zeros (index du bit à 1 le plus faible, 0..63). Précondition : x != 0
static inline int alu_ctz64(uint64_t x) {
    static const int debruijn64[64] = {
        0,  1, 48,  2, 57, 49, 28,  3, 61, 58, 50, 42, 38, 29, 17,  4,
        62, 55, 59, 36, 53, 51, 43, 22, 45, 39, 33, 30, 24, 18, 12,  5,
        63, 47, 56, 27, 60, 41, 37, 16, 54, 35, 52, 21, 44, 32, 23, 11,
        46, 26, 40, 15, 34, 20, 31, 10, 25, 14, 19,  9, 13,  8,  7,  6
    };
    if (x == 0) return 64;
    uint64_t lsb = x & (0ULL - x);
    return debruijn64[(lsb * 0x03F79D71B4CB0A89ULL) >> 58];
}

// Count Leading Zeros (nombre de zéros en tête avant le bit à 1 le plus fort, 0..64)
static inline int alu_clz64(uint64_t x) {
    static const int debruijn64[64] = {
        63, 16, 62,  7, 15, 36, 61,  3,  6, 14, 22, 26, 35, 47, 60,  2,
         9,  5, 28, 11, 13, 21, 42, 19, 25, 31, 34, 40, 46, 52, 59,  1,
        17,  8, 37,  4, 23, 27, 48, 10, 29, 12, 43, 20, 32, 41, 53, 18,
        38, 24, 49, 30, 44, 33, 54, 39, 50, 45, 55, 51, 56, 57, 58,  0
    };
    if (x == 0) return 64;
    x |= x >> 1;
    x |= x >> 2;
    x |= x >> 4;
    x |= x >> 8;
    x |= x >> 16;
    x |= x >> 32;
    return debruijn64[(uint64_t)(x * 0x03F79D71B4CB0A89ULL) >> 58];
}

// Population Count (nombre total de bits à 1)
static inline int alu_popcount64(uint64_t x) {
    x = x - ((x >> 1) & 0x5555555555555555ULL);
    x = (x & 0x3333333333333333ULL) + ((x >> 2) & 0x3333333333333333ULL);
    x = (x + (x >> 4)) & 0x0F0F0F0F0F0F0F0FULL;
    return (int)((x * 0x0101010101010101ULL) >> 56);
}

// =========================================================================
// 3. DRAPEAUX DE BASE (Z, N, PF) ET P-CODE (SCARRY, SBORROW, CARRY)
// =========================================================================

static inline void eval_zn(uint64_t res, uint8_t size, uint8_t *out_z, uint8_t *out_n) {
    uint64_t mask = alu_size_mask(size);
    uint64_t msb  = alu_sign_mask(size);
    if (mask == 0) return;

    res &= mask;
    if (out_z) *out_z = (res == 0) ? 1 : 0;
    if (out_n) *out_n = ((res & msb) != 0) ? 1 : 0;
}

// Drapeau de parité x86/Z80 (1 si nombre pair de bits à 1 dans l'octet bas)
static inline uint8_t eval_parity(uint64_t res) {
    uint8_t b = (uint8_t)(res & 0xFF);
    b ^= b >> 4;
    b ^= b >> 2;
    b ^= b >> 1;
    return (uint8_t)(~b & 1);
}

// Retenue non signée : a + b
static inline uint64_t eval_carry(uint64_t a, uint64_t b, uint8_t size) {
    uint64_t mask = alu_size_mask(size);
    if (mask == 0) return 0;
    a &= mask; b &= mask;
    return (((a + b) & mask) < a) ? 1 : 0;
}

// Emprunt non signé : a - b (1 si a < b)
static inline uint64_t eval_borrow(uint64_t a, uint64_t b, uint8_t size) {
    uint64_t mask = alu_size_mask(size);
    if (mask == 0) return 0;
    return ((a & mask) < (b & mask)) ? 1 : 0;
}

// Débordement signé (Overflow V/OF) : a + b
static inline uint64_t eval_scarry(uint64_t a, uint64_t b, uint8_t size) {
    uint64_t msb = alu_sign_mask(size);
    if (msb == 0) return 0;
    uint64_t res = a + b;
    return ((~(a ^ b) & (a ^ res)) & msb) ? 1 : 0;
}

// Débordement signé (Overflow V/OF) : a - b
static inline uint64_t eval_sborrow(uint64_t a, uint64_t b, uint8_t size) {
    uint64_t msb = alu_sign_mask(size);
    if (msb == 0) return 0;
    uint64_t res = a - b;
    return (((a ^ b) & (a ^ res)) & msb) ? 1 : 0;
}

// =========================================================================
// 4. ARITHMÉTIQUE AVEC RETENUE (ADC / SBC)
// =========================================================================

static inline uint64_t eval_adc(uint64_t a, uint64_t b, uint8_t c_in, uint8_t size,
                                uint8_t *out_carry, uint8_t *out_overflow) {
    uint64_t mask = alu_size_mask(size);
    a &= mask; b &= mask; c_in &= 1;

    uint64_t t   = (a + b) & mask;
    uint64_t res = (t + c_in) & mask;

    if (out_carry)    *out_carry    = ((t < a) || (res < t)) ? 1 : 0;
    if (out_overflow) *out_overflow = (uint8_t)(eval_scarry(a, b, size) ^ eval_scarry(t, c_in, size));
    return res;
}

static inline uint64_t eval_sbc(uint64_t a, uint64_t b, uint8_t b_in, uint8_t size,
                                uint8_t *out_borrow, uint8_t *out_overflow) {
    uint64_t mask = alu_size_mask(size);
    a &= mask; b &= mask; b_in &= 1;

    uint64_t t   = (a - b) & mask;
    uint64_t res = (t - b_in) & mask;

    if (out_borrow)   *out_borrow   = ((a < b) || (t < b_in)) ? 1 : 0;
    if (out_overflow) *out_overflow = (uint8_t)(eval_sborrow(a, b, size) ^ eval_sborrow(t, b_in, size));
    return res;
}

// =========================================================================
// 5. DÉCALAGES ET ROTATIONS (SHL, SHR, SAR, ROL, ROR, RCL, RCR)
// =========================================================================

static inline uint64_t eval_shl(uint64_t a, uint64_t shift, uint8_t size,
                                uint8_t *out_carry, uint8_t *out_overflow) {
    uint8_t bits  = size * 8;
    uint64_t mask = alu_size_mask(size);
    a &= mask;
    if (shift == 0) return a;

    if (out_carry) *out_carry = (shift <= bits) ? (uint8_t)((a >> (bits - shift)) & 1) : 0;
    uint64_t res = (shift < bits) ? ((a << shift) & mask) : 0;

    if (out_overflow && shift == 1) {
        *out_overflow = (((a ^ res) & alu_sign_mask(size)) != 0) ? 1 : 0;
    }
    return res;
}

static inline uint64_t eval_shr(uint64_t a, uint64_t shift, uint8_t size,
                                uint8_t *out_carry, uint8_t *out_overflow) {
    uint8_t bits  = size * 8;
    uint64_t mask = alu_size_mask(size);
    a &= mask;
    if (shift == 0) return a;

    if (out_carry) *out_carry = (shift <= bits) ? (uint8_t)((a >> (shift - 1)) & 1) : 0;
    if (out_overflow && shift == 1) *out_overflow = (uint8_t)((a >> (bits - 1)) & 1);

    return (shift < bits) ? (a >> shift) : 0;
}

static inline uint64_t eval_sar(uint64_t a, uint64_t shift, uint8_t size,
                                uint8_t *out_carry, uint8_t *out_overflow) {
    uint8_t bits  = size * 8;
    uint64_t mask = alu_size_mask(size);
    a &= mask;
    if (shift == 0) return a;

    uint8_t sign = (a & alu_sign_mask(size)) ? 1 : 0;
    if (out_carry) *out_carry = (shift <= bits) ? (uint8_t)((a >> (shift - 1)) & 1) : sign;
    if (out_overflow && shift == 1) *out_overflow = 0;

    if (shift >= bits) return sign ? mask : 0;
    uint64_t res = a >> shift;
    if (sign) res |= (mask << (bits - shift)) & mask;
    return res;
}

static inline uint64_t eval_rol(uint64_t a, uint64_t shift, uint8_t size,
                                uint8_t *out_carry, uint8_t *out_overflow) {
    uint8_t bits  = size * 8;
    uint64_t mask = alu_size_mask(size);
    a &= mask;

    uint64_t s = shift % bits;
    uint64_t res = (s == 0) ? a : (((a << s) | (a >> (bits - s))) & mask);

    if (shift != 0) {
        uint8_t c = (uint8_t)(res & 1);
        if (out_carry) *out_carry = c;
        if (out_overflow && shift == 1) *out_overflow = ((uint8_t)((res >> (bits - 1)) & 1)) ^ c;
    }
    return res;
}

static inline uint64_t eval_ror(uint64_t a, uint64_t shift, uint8_t size,
                                uint8_t *out_carry, uint8_t *out_overflow) {
    uint8_t bits  = size * 8;
    uint64_t mask = alu_size_mask(size);
    a &= mask;

    uint64_t s = shift % bits;
    uint64_t res = (s == 0) ? a : (((a >> s) | (a << (bits - s))) & mask);

    if (shift != 0) {
        uint8_t msb = (uint8_t)((res >> (bits - 1)) & 1);
        if (out_carry) *out_carry = msb;
        if (out_overflow && shift == 1) *out_overflow = msb ^ ((uint8_t)((res >> (bits - 2)) & 1));
    }
    return res;
}

static inline uint64_t eval_rcl(uint64_t a, uint64_t shift, uint8_t c_in, uint8_t size,
                                uint8_t *out_carry, uint8_t *out_overflow) {
    uint8_t bits  = size * 8;
    uint64_t mask = alu_size_mask(size);
    a &= mask;
    uint8_t c = c_in & 1;

    uint64_t s = shift % (bits + 1);
    for (uint64_t i = 0; i < s; i++) {
        uint8_t next_c = (uint8_t)((a >> (bits - 1)) & 1);
        a = ((a << 1) | c) & mask;
        c = next_c;
    }

    if (shift != 0) {
        if (out_carry) *out_carry = c;
        if (out_overflow && shift == 1) *out_overflow = ((uint8_t)((a >> (bits - 1)) & 1)) ^ c;
    }
    return a;
}

static inline uint64_t eval_rcr(uint64_t a, uint64_t shift, uint8_t c_in, uint8_t size,
                                uint8_t *out_carry, uint8_t *out_overflow) {
    uint8_t bits  = size * 8;
    uint64_t mask = alu_size_mask(size);
    a &= mask;
    uint8_t c = c_in & 1;

    if (shift == 1 && out_overflow) {
        *out_overflow = ((uint8_t)((a >> (bits - 1)) & 1)) ^ c;
    }

    uint64_t s = shift % (bits + 1);
    for (uint64_t i = 0; i < s; i++) {
        uint8_t next_c = (uint8_t)(a & 1);
        a = (a >> 1) | ((uint64_t)c << (bits - 1));
        c = next_c;
    }

    if (shift != 0 && out_carry) *out_carry = c;
    return a;
}
