#include <stdatomic.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>
#include <string.h>
#include <ctype.h>

#include "decomp_dream.h"
//#include "mg_utils.h"

int ctz64_debruijn(uint64_t x) {
    // Table précalculée pour la constante 0x03F79D71B4CB0A89
    static const int table[64] = {
         0, 47,  1, 56, 48, 27,  2, 60,
        57, 49, 41, 37, 28, 16,  3, 61,
        54, 58, 35, 52, 50, 42, 21, 44,
        38, 32, 29, 23, 17, 11,  4, 62,
        46, 55, 26, 59, 40, 36, 15, 53,
        34, 51, 20, 43, 31, 22, 10, 45,
        25, 39, 14, 33, 19, 30,  9, 24,
        13, 18,  8, 12,  7,  6,  5, 63
    };

    // Isolation du LSB + Multiplication 64 bits + Extraction des 6 bits de poids fort
    return table[((uint64_t)((x & -x) * 0x03F79D71B4CB0A89ULL)) >> 58];
}
int clz64_debruijn(uint64_t x) {
    // Table précalculée donnant directement le nombre de zéros en tête (0 à 63)
    // pour la constante 0x03F79D71B4CB0A89ULL après étalement des bits
    static const int table[64] = {
        63, 16, 62,  7, 15, 36, 61,  3,
         6, 14, 22, 26, 35, 47, 60,  2,
         9,  5, 28, 11, 13, 21, 42, 19,
        25, 31, 34, 40, 46, 52, 59,  1,
        17,  8, 37,  4, 23, 27, 48, 10,
        29, 12, 43, 20, 32, 41, 53, 18,
        38, 24, 49, 30, 44, 33, 54, 39,
        50, 45, 55, 51, 56, 57, 58,  0
    };

    // 1. Étalement du bit à 1 le plus à gauche sur tous les bits à sa droite (6 étapes)
    x |= x >> 1;
    x |= x >> 2;
    x |= x >> 4;
    x |= x >> 8;
    x |= x >> 16;
    x |= x >> 32;

    // 2. Multiplication par la séquence de De Bruijn 64 bits + extraction des 6 bits forts
    return table[(uint64_t)(x * 0x03F79D71B4CB0A89ULL) >> 58];
}

static VARIABLE lift_operand(const OPERAND *op, uint8_t size, uint8_t ptr_size,
                             bool deref, bool is_jump_target,
                             Instructions *ir, uint16_t *tmp_cnt, VARIABLE *out_ea) {
    VARIABLE none = {0};
    if (out_ea) *out_ea = none;

    switch (op->type) {
        case OPER_IMM:
            return var_const(size, (uint64_t)op->val);

        case OPER_ADDR: {
            VARIABLE ea = var_const(ptr_size, (uint64_t)op->val);
            if (is_jump_target || !deref) return ea;
            if (out_ea) *out_ea = ea;
            VARIABLE val_tmp = var_temp(size, (*tmp_cnt)++);
            emit_op(ir, UOP_LOAD, val_tmp, ea, none);
            return val_tmp;
        }

        case OPER_REG:
            return var_reg(size, op->base);

        case OPER_MEM_IND: {
            // 1. Adresse du pointeur en Zero Page : zp (ou (zp + X) & 0xFF)
            VARIABLE ptr_addr = var_const(ptr_size, (uint64_t)(uint8_t)op->val);
            if (op->base != REG_NONE) {
                VARIABLE t_zp   = var_temp(ptr_size, (*tmp_cnt)++);
                VARIABLE t_wrap = var_temp(ptr_size, (*tmp_cnt)++);
                emit_op(ir, UOP_ADD, t_zp,   ptr_addr, var_reg(ptr_size, op->base));
                emit_op(ir, UOP_AND, t_wrap, t_zp,     var_const(ptr_size, 0xFF));
                ptr_addr = t_wrap;
            }

            // 2. Lecture du pointeur 16 bits (ptr_size) en Zero Page
            VARIABLE ea = var_temp(ptr_size, (*tmp_cnt)++);
            emit_op(ir, UOP_LOAD, ea, ptr_addr, none);

            // 3. Post-indexation éventuelle : + Y pour ($zp),Y
            if (op->index != REG_NONE) {
                VARIABLE t_ea = var_temp(ptr_size, (*tmp_cnt)++);
                emit_op(ir, UOP_ADD, t_ea, ea, var_reg(ptr_size, op->index));
                ea = t_ea;
            }

            if (!deref) return ea;

            // 4. Lecture de la valeur 8 bits finale (ou renvoi de dst_ea pour STA)
            if (out_ea) *out_ea = ea;
            VARIABLE val_tmp = var_temp(size, (*tmp_cnt)++);
            emit_op(ir, UOP_LOAD, val_tmp, ea, none);
            return val_tmp;
        }
        case OPER_MEM:
        case OPER_MEM_POSTINC:
        case OPER_MEM_PREDEC: {
            VARIABLE base = var_reg(ptr_size, op->base);
            if (op->type == OPER_MEM_PREDEC) {
                emit_op(ir, UOP_SUB, base, base, var_const(ptr_size, size));
            }

            VARIABLE ea = base;
            if (op->index != REG_NONE) {
                VARIABLE idx_val = var_reg(ptr_size, op->index);
                // Gestion du scale (ex: [rax + rbx*4] sur x86_64) !
                if (op->scale > 1) {
                    VARIABLE t_mul = var_temp(ptr_size, (*tmp_cnt)++);
                    emit_op(ir, UOP_MUL, t_mul, idx_val, var_const(ptr_size, op->scale));
                    idx_val = t_mul;
                }
                VARIABLE t_idx = var_temp(ptr_size, (*tmp_cnt)++);
                emit_op(ir, UOP_ADD, t_idx, ea, idx_val);
                ea = t_idx;
            }
            if (op->val != 0) {
                VARIABLE t_disp = var_temp(ptr_size, (*tmp_cnt)++);
                emit_op(ir, UOP_ADD, t_disp, ea, var_const(ptr_size, (uint64_t)op->val));
                ea = t_disp;
            }

            if (!deref) return ea;

            if (out_ea) *out_ea = ea;
            VARIABLE val_tmp = var_temp(size, (*tmp_cnt)++);
            emit_op(ir, UOP_LOAD, val_tmp, ea, none);

            if (op->type == OPER_MEM_POSTINC) {
                emit_op(ir, UOP_ADD, base, base, var_const(ptr_size, size));
            }
            return val_tmp;
        }
        default:
            return none;
    }
}

// Instruction
typedef struct {
    uint64_t address;
    uint16_t opcode;
    uint16_t def_idx;
    uint8_t  size;
    OPERAND  ops[MAX_OPERANDS];
} INSTRUCTION;
VEC_DEF(INSTRUCTION, InstructionVec);

// Instruction pour décrire l'instruction set
typedef struct {
    uint32_t mask;                       // Masque binaire (ex: 0xFF, 0xF8, 0xFFFF, 0xF1C0)
    uint32_t pattern;                    // Motif attendu (ex: 0x89, 0x50, 0x0FAF, 0x2000)
    int8_t   modrm_ext;                  // -1 = aucun, 0..7 = bits reg de ModR/M (/0../7)
    uint16_t opcode;                     // Ton OpcodeID universel (OP_MOV, OP_ADD, OP_RET...)
    uint8_t width;                       //1, 2, 4 ou 8 octets (0 = taille par défaut du CPU).
    uint8_t flags;                       //masque des drapeaux modifiés (FL_Z = 1, FL_N = 2, FL_C = 4, FL_V = 8, FL_ZN = 3, FL_ALL = 15, FL_NONE = 0).
    uint8_t  op_encodings[MAX_OPERANDS]; // ENC_* pour ops[0], ops[1]...
    char     name[NAME_LEN];             // Mnémonique natif du CPU ("ret", "rts", "move.l")
    char     info[INFO_LEN];             // Description / commentaire automatique façon IDA
} INSTRUCTION_DEF;

// Table des sections du code 
typedef struct {
    size_t position;                 // Offset dans le fichier (PointerToRawData / sh_offset)
    size_t size;                     // Taille en octets (SizeOfRawData / sh_size)
    size_t depart;                   // Start Id in case of multiple .text
    char   section_name[SEC_NAME_LEN];
} SECTION;
VEC_DEF(SECTION, SectionVec);

// Table des symboles
typedef struct {
    uint64_t address;
    uint16_t section_idx;              // Index de section (base 0)
    char   symbol_name[SYM_NAME_LEN];
} SYMBOL;
VEC_DEF(SYMBOL, SymbolVec);

// Vecteur d'adresses internes (loc_XXXX)
VEC_DEF(uint64_t, AddrVec);

// Vecteur d'adresses table de reallocation
typedef struct {
    uint16_t src_section;   // Section contenant l'instruction (ex: .text)
    uint16_t dst_section;   // Section cible (ex: .data), ou 0xFFFF si symbole externe
    uint64_t patch_offset;  // Offset 64-bit du trou à patcher dans src_section
    int64_t  addend;        // Décalage ajouté (ex: +8 pour tableau[2], 0 sur Amiga Hunk)
    int32_t  sym_idx;       // Index dans SymbolVec (-1 si résolu par adresse, >= 0 pour appel externe)
} RELOCATOR;
VEC_DEF(RELOCATOR, RelocVec);

// Tete de lecture du fichier
typedef struct {
    ARCH_LIFT_INFO         ali;
    bool                   big_endian;
    uint8_t                reading_mode; // 1 = flux d'octets (x86), 2 = mots 16-bit (68k, AVR)
    const INSTRUCTION_DEF *lexicon;
    size_t                 lex_size;
    size_t                 to_read;      // Octets restants dans le buffer
    const uint8_t         *next;         // Tête de lecture courante
    uint64_t               addr;         // Adresse virtuelle/offset courant (pratique pour les sauts !)
    uint16_t               section_id;
    SymbolVec             *symbols;
} LECTURE_HEAD;
// Lis 1 octet
static inline uint8_t head_read8(LECTURE_HEAD *h) {
    if (h->to_read == 0) return 0;
    uint8_t val = *h->next++;
    h->to_read--;
    h->addr++;
    return val;
}
// Lis 2 octets
static inline uint16_t head_read16(LECTURE_HEAD *h) {
    if (h->to_read < 2) return 0;
    uint16_t b0 = *h->next;
    uint16_t b1 = *(h->next + 1);
    h->next    += 2;
    h->to_read -= 2;
    h->addr    += 2;
    return h->big_endian ? (uint16_t)((b0 << 8) | b1)
                         : (uint16_t)((b1 << 8) | b0);
}
// Lis 4 octets
static inline uint32_t head_read32(LECTURE_HEAD *h) {
    uint32_t a = head_read16(h);
    uint32_t b = head_read16(h);
    return h->big_endian ? ((a << 16) | b) : ((b << 16) | a);
}
// Lis 8 octets
static inline uint64_t head_read64(LECTURE_HEAD *h) {
    uint64_t a = head_read32(h);
    uint64_t b = head_read32(h);
    return h->big_endian ? ((a << 32) | b) : ((b << 32) | a);
}
// Registres de decodage d'instruction
typedef struct {
    LECTURE_HEAD *head;
    uint32_t      op_word;
    uint64_t      start_addr;
    uint8_t       rex;
    uint8_t       width;
    OPERAND       modrm_reg;
    OPERAND       modrm_rm;
} DECODE_CTX;

/* =========================================================================
 * B. INSTRUCTIONS SETS
 * ========================================================================= */

// Alias de compatibilité pour ne rien casser dans LEXICON_X86_64 et decode_next :
#define OP_NOP   UOP_NOP
#define OP_MOV   UOP_COPY
#define OP_LEA   UOP_LEA
#define OP_ADD   UOP_ADD
#define OP_SUB   UOP_SUB
#define OP_MUL   UOP_MUL
#define OP_DIV   UOP_DIV
#define OP_AND   UOP_AND
#define OP_OR    UOP_OR
#define OP_XOR   UOP_XOR
#define OP_SHL   UOP_SHL
#define OP_SHR   UOP_SHR
#define OP_SAR   UOP_SAR
#define OP_CMP   UOP_CMP
#define OP_TEST  UOP_TEST
#define OP_PUSH  UOP_PUSH
#define OP_POP   UOP_POP
#define OP_CALL  UOP_CALL
#define OP_RET   UOP_RET
#define OP_JMP   UOP_JMP
#define OP_JE    UOP_JE
#define OP_JNE   UOP_JNE
#define OP_JL    UOP_JL
#define OP_JGE   UOP_JGE
#define OP_JG    UOP_JG
#define OP_JLE   UOP_JLE
#define OP_TRAP  UOP_TRAP
#define OP_DB    UOP_DB

// Masques de drapeaux CPU (à placer juste au-dessus de INSTRUCTION_DEF) :
enum {
    FL_NONE = 0,
    FL_Z    = 1 << 0,
    FL_N    = 1 << 1,
    FL_C    = 1 << 2,
    FL_V    = 1 << 3,
    FL_ZN   = FL_Z | FL_N,
    FL_ZNC   = FL_Z | FL_N | FL_C,
    FL_ZNCV = FL_Z | FL_N | FL_C | FL_V
};

const INSTRUCTION_DEF LEXICON_X86_64[] = {
    // --- Contrôle de base ---
    { 0xFF,   0x90,   -1, UOP_NOP,  0, FL_NONE, { ENC_NONE,       ENC_NONE },      "nop",    "No operation" },
    { 0xFF,   0xC3,   -1, UOP_RET,  0, FL_NONE, { ENC_NONE,       ENC_NONE },      "ret",    "Return from procedure" },

    // --- Pile (PUSH / POP registres) ---
    { 0xF8,   0x50,   -1, UOP_PUSH, 0, FL_NONE, { ENC_OP_REG,     ENC_NONE },      "push",   "Push register onto stack" },
    { 0xF8,   0x58,   -1, UOP_POP,  0, FL_NONE, { ENC_OP_REG,     ENC_NONE },      "pop",    "Pop top of stack into register" },

    // --- Transfert de données (MOV / LEA / MOVSXD) ---
    { 0xFF,   0x89,   -1, UOP_COPY, 0, FL_NONE, { ENC_MODRM_RM,   ENC_MODRM_REG }, "mov",    "Move register to r/m" },
    { 0xFF,   0x8B,   -1, UOP_COPY, 0, FL_NONE, { ENC_MODRM_REG,  ENC_MODRM_RM },  "mov",    "Move r/m to register" },
    { 0xF8,   0xB8,   -1, UOP_COPY, 0, FL_NONE, { ENC_OP_REG_VAR, ENC_IMM32_64 },  "mov",    "Move immediate to register" },
    { 0xFF,   0xC7,    0, UOP_COPY, 4, FL_NONE, { ENC_MODRM_RM,   ENC_IMM32 },     "mov",    "Move immediate32 to r/m" },
    { 0xFF,   0x8D,   -1, UOP_LEA,  0, FL_NONE, { ENC_MODRM_REG,  ENC_MODRM_RM },  "lea",    "Load effective address" },
    { 0xFF,   0x63,   -1, UOP_EXT,  4, FL_NONE, { ENC_MODRM_REG,  ENC_MODRM_RM },  "movsxd", "Move doubleword to quadword with sign-extension" },

    // --- Groupe 2 (0xD1 / 0xC1 : Décalages logiques et arithmétiques SHL, SHR, SAR) ---
    { 0xFF,   0xD1,    4, UOP_SHL,  0, FL_ZNCV, { ENC_MODRM_RM,   ENC_NONE },      "shl",    "Shift left by 1" },
    { 0xFF,   0xD1,    5, UOP_SHR,  0, FL_ZNCV, { ENC_MODRM_RM,   ENC_NONE },      "shr",    "Logical shift right by 1" },
    { 0xFF,   0xD1,    7, UOP_SAR,  0, FL_ZNCV, { ENC_MODRM_RM,   ENC_NONE },      "sar",    "Arithmetic shift right by 1" },
    { 0xFF,   0xC1,    4, UOP_SHL,  0, FL_ZNCV, { ENC_MODRM_RM,   ENC_IMM8 },      "shl",    "Shift left by imm8" },
    { 0xFF,   0xC1,    5, UOP_SHR,  0, FL_ZNCV, { ENC_MODRM_RM,   ENC_IMM8 },      "shr",    "Logical shift right by imm8" },
    { 0xFF,   0xC1,    7, UOP_SAR,  0, FL_ZNCV, { ENC_MODRM_RM,   ENC_IMM8 },      "sar",    "Arithmetic shift right by imm8" },
    
    // --- Arithmétique & Logique (r/m, reg) ---
    { 0xFF,   0x01,   -1, UOP_ADD,  0, FL_ZNCV, { ENC_MODRM_RM,   ENC_MODRM_REG }, "add",    "Add register to r/m" },
    { 0xFF,   0x03,   -1, UOP_ADD,  0, FL_ZNCV, { ENC_MODRM_REG,  ENC_MODRM_RM },  "add",    "Add r/m to register" },
    { 0xFF,   0x29,   -1, UOP_SUB,  0, FL_ZNCV, { ENC_MODRM_RM,   ENC_MODRM_REG }, "sub",    "Subtract register from r/m" },
    { 0xFF,   0x2B,   -1, UOP_SUB,  0, FL_ZNCV, { ENC_MODRM_REG,  ENC_MODRM_RM },  "sub",    "Subtract r/m from register" },
    { 0xFF,   0x21,   -1, UOP_AND,  0, FL_ZNCV, { ENC_MODRM_RM,   ENC_MODRM_REG }, "and",    "Logical AND" },
    { 0xFF,   0x09,   -1, UOP_OR,   0, FL_ZNCV, { ENC_MODRM_RM,   ENC_MODRM_REG }, "or",     "Logical inclusive OR" },
    { 0xFF,   0x31,   -1, UOP_XOR,  0, FL_ZNCV, { ENC_MODRM_RM,   ENC_MODRM_REG }, "xor",    "Logical exclusive OR" },
    { 0xFF,   0x39,   -1, UOP_CMP,  0, FL_ZNCV, { ENC_MODRM_RM,   ENC_MODRM_REG }, "cmp",    "Compare register with r/m" },
    { 0xFF,   0x3B,   -1, UOP_CMP,  0, FL_ZNCV, { ENC_MODRM_REG,  ENC_MODRM_RM },  "cmp",    "Compare r/m with register" },
    { 0xFF,   0x85,   -1, UOP_TEST, 0, FL_ZNCV, { ENC_MODRM_RM,   ENC_MODRM_REG }, "test",   "Logical compare (sets flags)" },
    { 0xFFFF, 0x0FAF, -1, UOP_MUL,  0, FL_ZN,   { ENC_MODRM_REG,  ENC_MODRM_RM },  "imul",   "Signed multiply" },

    // --- Groupe 1 (0x83 /0..7 : Opérations avec immédiat 8 bits signé) ---
    { 0xFF,   0x83,    1, UOP_OR,   0, FL_ZNCV, { ENC_MODRM_RM,   ENC_IMM8 },      "or",     "Logical OR sign-extended imm8" },
    { 0xFF,   0x83,    4, UOP_AND,  0, FL_ZNCV, { ENC_MODRM_RM,   ENC_IMM8 },      "and",    "Logical AND sign-extended imm8" },
    { 0xFF,   0x83,    6, UOP_XOR,  0, FL_ZNCV, { ENC_MODRM_RM,   ENC_IMM8 },      "xor",    "Logical XOR sign-extended imm8" },
    { 0xFF,   0x83,    0, UOP_ADD,  0, FL_ZNCV, { ENC_MODRM_RM,   ENC_IMM8 },      "add",    "Add sign-extended imm8 to r/m" },
    { 0xFF,   0x83,    5, UOP_SUB,  0, FL_ZNCV, { ENC_MODRM_RM,   ENC_IMM8 },      "sub",    "Subtract sign-extended imm8 from r/m" },
    { 0xFF,   0x83,    7, UOP_CMP,  0, FL_ZNCV, { ENC_MODRM_RM,   ENC_IMM8 },      "cmp",    "Compare sign-extended imm8 with r/m" },

    // --- Groupe 5 (0xFF /0..6 : INC, DEC, CALL indirect, JMP indirect, PUSH indirect) ---
    { 0xFF,   0xFF,    0, UOP_ADD,  0, FL_ZNCV, { ENC_MODRM_RM,   ENC_NONE },      "inc",    "Increment r/m by 1" },
    { 0xFF,   0xFF,    1, UOP_SUB,  0, FL_ZNCV, { ENC_MODRM_RM,   ENC_NONE },      "dec",    "Decrement r/m by 1" },
    { 0xFF,   0xFF,    2, UOP_CALL, 0, FL_NONE, { ENC_MODRM_RM,   ENC_NONE },      "call",   "Call procedure (indirect)" },
    { 0xFF,   0xFF,    4, UOP_JMP,  0, FL_NONE, { ENC_MODRM_RM,   ENC_NONE },      "jmp",    "Jump (indirect)" },
    { 0xFF,   0xFF,    6, UOP_PUSH, 0, FL_NONE, { ENC_MODRM_RM,   ENC_NONE },      "push",   "Push r/m onto stack" },

    // --- Appels et Sauts directs (rel8 / rel32) ---
    { 0xFF,   0xE8,   -1, UOP_CALL, 0, FL_NONE, { ENC_REL32,      ENC_NONE },      "call",   "Call procedure (relative)" },
    { 0xFF,   0xE9,   -1, UOP_JMP,  0, FL_NONE, { ENC_REL32,      ENC_NONE },      "jmp",    "Unconditional jump (near)" },
    { 0xFF,   0xEB,   -1, UOP_JMP,  0, FL_NONE, { ENC_REL8,       ENC_NONE },      "jmp",    "Unconditional jump (short)" },

    // --- Sauts conditionnels courts (0x70..0x7F, rel8) ---
    { 0xFF,   0x72,   -1, UOP_JB,   0, FL_NONE, { ENC_REL8,       ENC_NONE },      "jb",     "Jump if below (CF=1)" },
    { 0xFF,   0x73,   -1, UOP_JAE,  0, FL_NONE, { ENC_REL8,       ENC_NONE },      "jae",    "Jump if above or equal (CF=0)" },
    { 0xFF,   0x76,   -1, UOP_JBE,  0, FL_NONE, { ENC_REL8,       ENC_NONE },      "jbe",    "Jump if below or equal (CF=1 or ZF=1)" },
    { 0xFF,   0x77,   -1, UOP_JA,   0, FL_NONE, { ENC_REL8,       ENC_NONE },      "ja",     "Jump if above (CF=0 and ZF=0)" },
    { 0xFF,   0x74,   -1, UOP_JE,   0, FL_NONE, { ENC_REL8,       ENC_NONE },      "je",     "Jump if equal (ZF=1)" },
    { 0xFF,   0x75,   -1, UOP_JNE,  0, FL_NONE, { ENC_REL8,       ENC_NONE },      "jne",    "Jump if not equal (ZF=0)" },
    { 0xFF,   0x7C,   -1, UOP_JL,   0, FL_NONE, { ENC_REL8,       ENC_NONE },      "jl",     "Jump if less (SF!=OF)" },
    { 0xFF,   0x7D,   -1, UOP_JGE,  0, FL_NONE, { ENC_REL8,       ENC_NONE },      "jge",    "Jump if greater or equal (SF=OF)" },
    { 0xFF,   0x7E,   -1, UOP_JLE,  0, FL_NONE, { ENC_REL8,       ENC_NONE },      "jle",    "Jump if less or equal (ZF=1 or SF!=OF)" },
    { 0xFF,   0x7F,   -1, UOP_JG,   0, FL_NONE, { ENC_REL8,       ENC_NONE },      "jg",     "Jump if greater (ZF=0 and SF=OF)" },

    // --- Sauts conditionnels longs (0x0F 0x80..0x8F, rel32) ---
    { 0xFFFF, 0x0F84, -1, UOP_JE,   0, FL_NONE, { ENC_REL32,      ENC_NONE },      "je",     "Jump near if equal (ZF=1)" },
    { 0xFFFF, 0x0F85, -1, UOP_JNE,  0, FL_NONE, { ENC_REL32,      ENC_NONE },      "jne",    "Jump near if not equal (ZF=0)" },
    { 0xFFFF, 0x0F8C, -1, UOP_JL,   0, FL_NONE, { ENC_REL32,      ENC_NONE },      "jl",     "Jump near if less (SF!=OF)" },
    { 0xFFFF, 0x0F8D, -1, UOP_JGE,  0, FL_NONE, { ENC_REL32,      ENC_NONE },      "jge",    "Jump near if greater or equal (SF=OF)" },
    { 0xFFFF, 0x0F8E, -1, UOP_JLE,  0, FL_NONE, { ENC_REL32,      ENC_NONE },      "jle",    "Jump near if less or equal (ZF=1 or SF!=OF)" },
    { 0xFFFF, 0x0F8F, -1, UOP_JG,   0, FL_NONE, { ENC_REL32,      ENC_NONE },      "jg",     "Jump near if greater (ZF=0 and SF=OF)" }
};
enum { LEXICON_X86_64_COUNT = sizeof(LEXICON_X86_64) / sizeof(LEXICON_X86_64[0]) };

const INSTRUCTION_DEF LEXICON_M68K[] = {
    // --- Contrôle & Pile (Masques exacts 0xFFFF en premier) ---
    { 0xFFFF, 0x4E71, -1, UOP_NOP,  4, FL_NONE, { ENC_NONE,        ENC_NONE },        "nop",     "No operation" },
    { 0xFFFF, 0x4E75, -1, UOP_RET,  4, FL_NONE, { ENC_NONE,        ENC_NONE },        "rts",     "Return from subroutine" },
    { 0xFFFF, 0x4E73, -1, UOP_RET,  4, FL_NONE, { ENC_NONE,        ENC_NONE },        "rte",     "Return from exception" },

    // --- Prologues / Épilogues C sur 68000 (LINK / UNLK) ---
    { 0xFFF8, 0x4E50, -1, UOP_PUSH, 4, FL_NONE, { ENC_M68K_AN_SRC, ENC_M68K_IMM16 },  "link",    "Link and allocate stack frame" },
    { 0xFFF8, 0x4E58, -1, UOP_POP,  4, FL_NONE, { ENC_M68K_AN_SRC, ENC_NONE },        "unlk",    "Unlink stack frame" },

    // --- Sauts, Appels & Boucles ---
    { 0xFFC0, 0x4E80, -1, UOP_CALL, 4, FL_NONE, { ENC_M68K_EA_SRC, ENC_NONE },        "jsr",     "Jump to subroutine" },
    { 0xFFC0, 0x4EC0, -1, UOP_JMP,  4, FL_NONE, { ENC_M68K_EA_SRC, ENC_NONE },        "jmp",     "Jump unconditionally" },
    { 0xFFF8, 0x51C8, -1, UOP_DBRA, 2, FL_NONE, { ENC_M68K_DN_SRC, ENC_M68K_REL16 },  "dbra",    "Decrement and branch until -1" },

    { 0xFF00, 0x6100, -1, UOP_CALL, 4, FL_NONE, { ENC_M68K_REL,    ENC_NONE },        "bsr",     "Branch to subroutine" },
    { 0xFF00, 0x6000, -1, UOP_JMP,  4, FL_NONE, { ENC_M68K_REL,    ENC_NONE },        "bra",     "Branch always" },
    { 0xFF00, 0x6700, -1, UOP_JE,   4, FL_NONE, { ENC_M68K_REL,    ENC_NONE },        "beq",     "Branch if equal (Z=1)" },
    { 0xFF00, 0x6600, -1, UOP_JNE,  4, FL_NONE, { ENC_M68K_REL,    ENC_NONE },        "bne",     "Branch if not equal (Z=0)" },
    { 0xFF00, 0x6C00, -1, UOP_JGE,  4, FL_NONE, { ENC_M68K_REL,    ENC_NONE },        "bge",     "Branch if greater or equal" },
    { 0xFF00, 0x6D00, -1, UOP_JL,   4, FL_NONE, { ENC_M68K_REL,    ENC_NONE },        "blt",     "Branch if less than" },
    { 0xFF00, 0x6E00, -1, UOP_JG,   4, FL_NONE, { ENC_M68K_REL,    ENC_NONE },        "bgt",     "Branch if greater than" },
    { 0xFF00, 0x6F00, -1, UOP_JLE,  4, FL_NONE, { ENC_M68K_REL,    ENC_NONE },        "ble",     "Branch if less or equal" },

    // --- Transfert de données (MOVEQ, LEA, MOVE.B / .W / .L) ---
    { 0xF100, 0x7000, -1, UOP_COPY, 4, FL_ZN,   { ENC_M68K_MOVEQ,  ENC_M68K_DN },     "moveq",   "Move quick 8-bit immediate to Dn" },
    { 0xF1C0, 0x41C0, -1, UOP_LEA,  4, FL_NONE, { ENC_M68K_EA_SRC, ENC_M68K_AN },     "lea",     "Load effective address into An" },
    { 0xF000, 0x1000, -1, UOP_COPY, 1, FL_ZN,   { ENC_M68K_EA_SRC, ENC_M68K_EA_DST }, "move.b",  "Move byte" },
    { 0xF000, 0x3000, -1, UOP_COPY, 2, FL_ZN,   { ENC_M68K_EA_SRC, ENC_M68K_EA_DST }, "move.w",  "Move word" },
    { 0xF000, 0x2000, -1, UOP_COPY, 4, FL_ZN,   { ENC_M68K_EA_SRC, ENC_M68K_EA_DST }, "move.l",  "Move longword" },

    // --- Arithmétique & Logique (ADD, SUB, AND, OR, EOR, CMP) ---
    { 0xF1C0, 0xD000, -1, UOP_ADD,  1, FL_ZNCV, { ENC_M68K_EA_SRC, ENC_M68K_DN },     "add.b",   "Add byte to Dn" },
    { 0xF1C0, 0xD040, -1, UOP_ADD,  2, FL_ZNCV, { ENC_M68K_EA_SRC, ENC_M68K_DN },     "add.w",   "Add word to Dn" },
    { 0xF1C0, 0xD080, -1, UOP_ADD,  4, FL_ZNCV, { ENC_M68K_EA_SRC, ENC_M68K_DN },     "add.l",   "Add longword to Dn" },
    { 0xF1C0, 0x9080, -1, UOP_SUB,  4, FL_ZNCV, { ENC_M68K_EA_SRC, ENC_M68K_DN },     "sub.l",   "Subtract longword from Dn" },
    { 0xF1C0, 0xC080, -1, UOP_AND,  4, FL_ZN,   { ENC_M68K_EA_SRC, ENC_M68K_DN },     "and.l",   "Logical AND longword with Dn" },
    { 0xF1C0, 0x8080, -1, UOP_OR,   4, FL_ZN,   { ENC_M68K_EA_SRC, ENC_M68K_DN },     "or.l",    "Logical OR longword with Dn" },
    { 0xF1C0, 0xB180, -1, UOP_XOR,  4, FL_ZN,   { ENC_M68K_DN,     ENC_M68K_EA_SRC }, "eor.l",   "Exclusive OR Dn with <ea>" },
    { 0xF1C0, 0xB080, -1, UOP_CMP,  4, FL_ZNCV, { ENC_M68K_EA_SRC, ENC_M68K_DN },     "cmp.l",   "Compare longword with Dn" },

    // --- Opérations immédiates (ADDI) ---
    { 0xFFC0, 0x0600, -1, UOP_ADD,  1, FL_ZNCV, { ENC_M68K_IMM16,  ENC_M68K_EA_SRC }, "addi.b",  "Add immediate byte" },
    { 0xFFC0, 0x0640, -1, UOP_ADD,  2, FL_ZNCV, { ENC_M68K_IMM16,  ENC_M68K_EA_SRC }, "addi.w",  "Add immediate word" },
    { 0xFFC0, 0x0680, -1, UOP_ADD,  4, FL_ZNCV, { ENC_M68K_IMM32,  ENC_M68K_EA_SRC }, "addi.l",  "Add immediate longword" },

    // --- Multiplication & Division signées ---
    { 0xF1C0, 0xC1C0, -1, UOP_MUL,  2, FL_ZNCV, { ENC_M68K_EA_SRC, ENC_M68K_DN },     "muls.w",  "Signed multiply" },
    { 0xF1C0, 0x81C0, -1, UOP_SDIV, 2, FL_ZNCV, { ENC_M68K_EA_SRC, ENC_M68K_DN },     "divs.w",  "Signed divide" },

    // --- Correction CLR (OP_DST = EA_SRC, OP_SRC = NONE -> dst = 0) ---
    { 0xFFC0, 0x4200, -1, UOP_COPY, 1, FL_ZN,   { ENC_M68K_EA_SRC, ENC_NONE },        "clr.b",   "Clear byte operand" },
    { 0xFFC0, 0x4240, -1, UOP_COPY, 2, FL_ZN,   { ENC_M68K_EA_SRC, ENC_NONE },        "clr.w",   "Clear word operand" },
    { 0xFFC0, 0x4280, -1, UOP_COPY, 4, FL_ZN,   { ENC_M68K_EA_SRC, ENC_NONE },        "clr.l",   "Clear longword operand" },

    // --- Manquants fréquents 16 bits (.w) et 8 bits (.b) ---
    { 0xF1C0, 0x9000, -1, UOP_SUB,  1, FL_ZNCV, { ENC_M68K_EA_SRC, ENC_M68K_DN },     "sub.b",   "Subtract byte from Dn" },
    { 0xF1C0, 0x9040, -1, UOP_SUB,  2, FL_ZNCV, { ENC_M68K_EA_SRC, ENC_M68K_DN },     "sub.w",   "Subtract word from Dn" },
    { 0xF1C0, 0xB000, -1, UOP_CMP,  1, FL_ZNCV, { ENC_M68K_EA_SRC, ENC_M68K_DN },     "cmp.b",   "Compare byte with Dn" },
    { 0xF1C0, 0xB040, -1, UOP_CMP,  2, FL_ZNCV, { ENC_M68K_EA_SRC, ENC_M68K_DN },     "cmp.w",   "Compare word with Dn" },
    { 0xFFC0, 0x0440, -1, UOP_SUB,  2, FL_ZNCV, { ENC_M68K_IMM16,  ENC_M68K_EA_SRC }, "subi.w",  "Subtract immediate word" },
    { 0xFFC0, 0x0480, -1, UOP_SUB,  4, FL_ZNCV, { ENC_M68K_IMM32,  ENC_M68K_EA_SRC }, "subi.l",  "Subtract immediate longword" },
    { 0xF1C0, 0x5040, -1, UOP_ADD,  2, FL_ZNCV, { ENC_M68K_IMM8_Q, ENC_M68K_EA_SRC }, "addq.w",  "Add quick (1..8) word to <ea>" },
    { 0xF1C0, 0x5140, -1, UOP_SUB,  2, FL_ZNCV, { ENC_M68K_IMM8_Q, ENC_M68K_EA_SRC }, "subq.w",  "Subtract quick (1..8) word from <ea>" },
    
    // --- Opérations rapides (ADDQ / SUBQ) & Test / Clear ---
    { 0xF1C0, 0x5080, -1, UOP_ADD,  4, FL_ZNCV, { ENC_M68K_IMM8_Q, ENC_M68K_EA_SRC }, "addq.l",  "Add quick (1..8) to <ea>" },
    { 0xF1C0, 0x5180, -1, UOP_SUB,  4, FL_ZNCV, { ENC_M68K_IMM8_Q, ENC_M68K_EA_SRC }, "subq.l",  "Subtract quick (1..8) from <ea>" },
    { 0xFFC0, 0x4A00, -1, UOP_TEST, 1, FL_ZN,   { ENC_M68K_EA_SRC, ENC_NONE },        "tst.b",   "Test byte operand" },
    { 0xFFC0, 0x4A40, -1, UOP_TEST, 2, FL_ZN,   { ENC_M68K_EA_SRC, ENC_NONE },        "tst.w",   "Test word operand" },
    { 0xFFC0, 0x4A80, -1, UOP_TEST, 4, FL_ZN,   { ENC_M68K_EA_SRC, ENC_NONE },        "tst.l",   "Test longword operand (set flags)" },

    // --- Extensions & Échanges (SWAP / EXT) ---
    { 0xFFF8, 0x4840, -1, UOP_SWAP, 4, FL_ZN,   { ENC_M68K_DN_SRC, ENC_NONE },        "swap",    "Swap register halves" },
    { 0xFFF8, 0x4880, -1, UOP_EXT,  2, FL_ZN,   { ENC_M68K_DN_SRC, ENC_NONE },        "ext.w",   "Sign-extend byte to word" },
    { 0xFFF8, 0x48C0, -1, UOP_EXT,  4, FL_ZN,   { ENC_M68K_DN_SRC, ENC_NONE },        "ext.l",   "Sign-extend word to longword" },

    // --- MOVEM (Sauvegarde / Restauration de registres) ---
    { 0xFFC0, 0x48C0, -1, UOP_PUSH, 4, FL_NONE, { ENC_M68K_REGMASK,   ENC_M68K_EA_SRC }, "movem.l", "Move multiple registers to memory" },
    { 0xFFC0, 0x4CC0, -1, UOP_POP,  4, FL_NONE, { ENC_M68K_REGMASK,   ENC_M68K_EA_SRC }, "movem.l", "Move multiple registers from memory" },

    // --- Manipulation de bits (BSET statique) ---
    { 0xFFC0, 0x08C0, -1, UOP_OR,   4, FL_ZN,   { ENC_M68K_IMM16,     ENC_M68K_EA_SRC }, "bset",    "Test a bit and set" },

    // --- Décalages (LSL / ASR) ---
    { 0xF1F8, 0xE148, -1, UOP_SHL,  2, FL_ZNCV, { ENC_M68K_SHIFT_IMM, ENC_M68K_DN_SRC }, "lsl.w",   "Logical shift left word (imm)" },
    { 0xF1F8, 0xE168, -1, UOP_SHL,  2, FL_ZNCV, { ENC_M68K_DN,        ENC_M68K_DN_SRC }, "lsl.w",   "Logical shift left word (reg)" },
    { 0xF1F8, 0xE080, -1, UOP_SAR,  4, FL_ZNCV, { ENC_M68K_SHIFT_IMM, ENC_M68K_DN_SRC }, "asr.l",   "Arithmetic shift right long (imm)" },
    { 0xF1F8, 0xE0A0, -1, UOP_SAR,  4, FL_ZNCV, { ENC_M68K_DN,        ENC_M68K_DN_SRC }, "asr.l",   "Arithmetic shift right long (reg)" }
};
enum { LEXICON_M68K_COUNT = sizeof(LEXICON_M68K) / sizeof(LEXICON_M68K[0]) };

const INSTRUCTION_DEF LEXICON_6502[] = {
    // --- Contrôle, Pile & Sauts ---
    { 0xFF, 0x00, -1, UOP_TRAP, 1, FL_NONE, { ENC_NONE,       ENC_NONE },      "brk", "Force Break / Software IRQ" },
    { 0xFF, 0x40, -1, UOP_RET,  2, FL_ZNCV, { ENC_NONE,       ENC_NONE },      "rti", "Return from Interrupt" },
    { 0xFF, 0x60, -1, UOP_RET,  2, FL_NONE, { ENC_NONE,       ENC_NONE },      "rts", "Return from Subroutine" },
    { 0xFF, 0x20, -1, UOP_CALL, 2, FL_NONE, { ENC_6502_ABS,   ENC_NONE },      "jsr", "Jump to Subroutine" },
    { 0xFF, 0x4C, -1, UOP_JMP,  2, FL_NONE, { ENC_6502_ABS,   ENC_NONE },      "jmp", "Jump Absolute" },
    { 0xFF, 0x6C, -1, UOP_JMP,  2, FL_NONE, { ENC_6502_IND,   ENC_NONE },      "jmp", "Jump Indirect ($xxxx)" },
    { 0xFF, 0xEA, -1, UOP_NOP,  1, FL_NONE, { ENC_NONE,       ENC_NONE },      "nop", "No Operation" },

    { 0xFF, 0x48, -1, UOP_PUSH, 1, FL_NONE, { ENC_6502_A,     ENC_NONE },      "pha", "Push Accumulator" },
    { 0xFF, 0x68, -1, UOP_POP,  1, FL_ZN,   { ENC_6502_A,     ENC_NONE },      "pla", "Pull Accumulator" },
    { 0xFF, 0x08, -1, UOP_PUSH, 1, FL_NONE, { ENC_6502_SR,    ENC_NONE },      "php", "Push Processor Status" },
    { 0xFF, 0x28, -1, UOP_POP,  1, FL_ZNCV, { ENC_6502_SR,    ENC_NONE },      "plp", "Pull Processor Status" },

    // --- Branchements relatifs ---
    { 0xFF, 0x10, -1, UOP_JGE,  2, FL_NONE, { ENC_6502_REL,   ENC_NONE },      "bpl", "Branch if Plus (N=0)" },
    { 0xFF, 0x30, -1, UOP_JL,   2, FL_NONE, { ENC_6502_REL,   ENC_NONE },      "bmi", "Branch if Minus (N=1)" },
    { 0xFF, 0x50, -1, UOP_JGE,  2, FL_NONE, { ENC_6502_REL,   ENC_NONE },      "bvc", "Branch if Overflow Clear (V=0)" },
    { 0xFF, 0x70, -1, UOP_JL,   2, FL_NONE, { ENC_6502_REL,   ENC_NONE },      "bvs", "Branch if Overflow Set (V=1)" },
    { 0xFF, 0x90, -1, UOP_JL,   2, FL_NONE, { ENC_6502_REL,   ENC_NONE },      "bcc", "Branch if Carry Clear (C=0)" },
    { 0xFF, 0xB0, -1, UOP_JGE,  2, FL_NONE, { ENC_6502_REL,   ENC_NONE },      "bcs", "Branch if Carry Set (C=1)" },
    { 0xFF, 0xD0, -1, UOP_JNE,  2, FL_NONE, { ENC_6502_REL,   ENC_NONE },      "bne", "Branch if Not Equal (Z=0)" },
    { 0xFF, 0xF0, -1, UOP_JE,   2, FL_NONE, { ENC_6502_REL,   ENC_NONE },      "beq", "Branch if Equal (Z=1)" },

    // --- Chargement (LDA, LDX, LDY) ---
    { 0xFF, 0xA9, -1, UOP_COPY, 1, FL_ZN,   { ENC_6502_A,     ENC_6502_IMM },  "lda", "Load A Immediate" },
    { 0xFF, 0xA5, -1, UOP_COPY, 1, FL_ZN,   { ENC_6502_A,     ENC_6502_ZP },   "lda", "Load A Zero Page" },
    { 0xFF, 0xB5, -1, UOP_COPY, 1, FL_ZN,   { ENC_6502_A,     ENC_6502_ZPX },  "lda", "Load A Zero Page,X" },
    { 0xFF, 0xAD, -1, UOP_COPY, 1, FL_ZN,   { ENC_6502_A,     ENC_6502_ABS },  "lda", "Load A Absolute" },
    { 0xFF, 0xBD, -1, UOP_COPY, 1, FL_ZN,   { ENC_6502_A,     ENC_6502_ABSX }, "lda", "Load A Absolute,X" },
    { 0xFF, 0xB9, -1, UOP_COPY, 1, FL_ZN,   { ENC_6502_A,     ENC_6502_ABSY }, "lda", "Load A Absolute,Y" },
    { 0xFF, 0xA1, -1, UOP_COPY, 1, FL_ZN,   { ENC_6502_A,     ENC_6502_INDX }, "lda", "Load A (Indirect,X)" },
    { 0xFF, 0xB1, -1, UOP_COPY, 1, FL_ZN,   { ENC_6502_A,     ENC_6502_INDY }, "lda", "Load A (Indirect),Y" },

    { 0xFF, 0xA2, -1, UOP_COPY, 1, FL_ZN,   { ENC_6502_X,     ENC_6502_IMM },  "ldx", "Load X Immediate" },
    { 0xFF, 0xA6, -1, UOP_COPY, 1, FL_ZN,   { ENC_6502_X,     ENC_6502_ZP },   "ldx", "Load X Zero Page" },
    { 0xFF, 0xB6, -1, UOP_COPY, 1, FL_ZN,   { ENC_6502_X,     ENC_6502_ZPY },  "ldx", "Load X Zero Page,Y" },
    { 0xFF, 0xAE, -1, UOP_COPY, 1, FL_ZN,   { ENC_6502_X,     ENC_6502_ABS },  "ldx", "Load X Absolute" },
    { 0xFF, 0xBE, -1, UOP_COPY, 1, FL_ZN,   { ENC_6502_X,     ENC_6502_ABSY }, "ldx", "Load X Absolute,Y" },

    { 0xFF, 0xA0, -1, UOP_COPY, 1, FL_ZN,   { ENC_6502_Y,     ENC_6502_IMM },  "ldy", "Load Y Immediate" },
    { 0xFF, 0xA4, -1, UOP_COPY, 1, FL_ZN,   { ENC_6502_Y,     ENC_6502_ZP },   "ldy", "Load Y Zero Page" },
    { 0xFF, 0xB4, -1, UOP_COPY, 1, FL_ZN,   { ENC_6502_Y,     ENC_6502_ZPX },  "ldy", "Load Y Zero Page,X" },
    { 0xFF, 0xAC, -1, UOP_COPY, 1, FL_ZN,   { ENC_6502_Y,     ENC_6502_ABS },  "ldy", "Load Y Absolute" },
    { 0xFF, 0xBC, -1, UOP_COPY, 1, FL_ZN,   { ENC_6502_Y,     ENC_6502_ABSX }, "ldy", "Load Y Absolute,X" },

    // --- Stockage (STA, STX, STY) ---
    { 0xFF, 0x85, -1, UOP_COPY, 1, FL_NONE, { ENC_6502_ZP,    ENC_6502_A },    "sta", "Store A Zero Page" },
    { 0xFF, 0x95, -1, UOP_COPY, 1, FL_NONE, { ENC_6502_ZPX,   ENC_6502_A },    "sta", "Store A Zero Page,X" },
    { 0xFF, 0x8D, -1, UOP_COPY, 1, FL_NONE, { ENC_6502_ABS,   ENC_6502_A },    "sta", "Store A Absolute" },
    { 0xFF, 0x9D, -1, UOP_COPY, 1, FL_NONE, { ENC_6502_ABSX,  ENC_6502_A },    "sta", "Store A Absolute,X" },
    { 0xFF, 0x99, -1, UOP_COPY, 1, FL_NONE, { ENC_6502_ABSY,  ENC_6502_A },    "sta", "Store A Absolute,Y" },
    { 0xFF, 0x81, -1, UOP_COPY, 1, FL_NONE, { ENC_6502_INDX,  ENC_6502_A },    "sta", "Store A (Indirect,X)" },
    { 0xFF, 0x91, -1, UOP_COPY, 1, FL_NONE, { ENC_6502_INDY,  ENC_6502_A },    "sta", "Store A (Indirect),Y" },

    { 0xFF, 0x86, -1, UOP_COPY, 1, FL_NONE, { ENC_6502_ZP,    ENC_6502_X },    "stx", "Store X Zero Page" },
    { 0xFF, 0x96, -1, UOP_COPY, 1, FL_NONE, { ENC_6502_ZPY,   ENC_6502_X },    "stx", "Store X Zero Page,Y" },
    { 0xFF, 0x8E, -1, UOP_COPY, 1, FL_NONE, { ENC_6502_ABS,   ENC_6502_X },    "stx", "Store X Absolute" },

    { 0xFF, 0x84, -1, UOP_COPY, 1, FL_NONE, { ENC_6502_ZP,    ENC_6502_Y },    "sty", "Store Y Zero Page" },
    { 0xFF, 0x94, -1, UOP_COPY, 1, FL_NONE, { ENC_6502_ZPX,   ENC_6502_Y },    "sty", "Store Y Zero Page,X" },
    { 0xFF, 0x8C, -1, UOP_COPY, 1, FL_NONE, { ENC_6502_ABS,   ENC_6502_Y },    "sty", "Store Y Absolute" },

    // --- Transferts, Incréments/Décréments & Flags ---
    { 0xFF, 0xAA, -1, UOP_COPY, 1, FL_ZN,   { ENC_6502_X,     ENC_6502_A },    "tax", "Transfer A to X" },
    { 0xFF, 0x8A, -1, UOP_COPY, 1, FL_ZN,   { ENC_6502_A,     ENC_6502_X },    "txa", "Transfer X to A" },
    { 0xFF, 0xA8, -1, UOP_COPY, 1, FL_ZN,   { ENC_6502_Y,     ENC_6502_A },    "tay", "Transfer A to Y" },
    { 0xFF, 0x98, -1, UOP_COPY, 1, FL_ZN,   { ENC_6502_A,     ENC_6502_Y },    "tya", "Transfer Y to A" },
    { 0xFF, 0xBA, -1, UOP_COPY, 1, FL_ZN,   { ENC_6502_X,     ENC_6502_SP },   "tsx", "Transfer Stack Pointer to X" },
    { 0xFF, 0x9A, -1, UOP_COPY, 1, FL_NONE, { ENC_6502_SP,    ENC_6502_X },    "txs", "Transfer X to Stack Pointer" },

    { 0xFF, 0xE8, -1, UOP_ADD,  1, FL_ZN,   { ENC_6502_X,     ENC_NONE },      "inx", "Increment X" },
    { 0xFF, 0xCA, -1, UOP_SUB,  1, FL_ZN,   { ENC_6502_X,     ENC_NONE },      "dex", "Decrement X" },
    { 0xFF, 0xC8, -1, UOP_ADD,  1, FL_ZN,   { ENC_6502_Y,     ENC_NONE },      "iny", "Increment Y" },
    { 0xFF, 0x88, -1, UOP_SUB,  1, FL_ZN,   { ENC_6502_Y,     ENC_NONE },      "dey", "Decrement Y" },

    { 0xFF, 0xE6, -1, UOP_ADD,  1, FL_ZN,   { ENC_6502_ZP,    ENC_NONE },      "inc", "Increment Memory Zero Page" },
    { 0xFF, 0xF6, -1, UOP_ADD,  1, FL_ZN,   { ENC_6502_ZPX,   ENC_NONE },      "inc", "Increment Memory Zero Page,X" },
    { 0xFF, 0xEE, -1, UOP_ADD,  1, FL_ZN,   { ENC_6502_ABS,   ENC_NONE },      "inc", "Increment Memory Absolute" },
    { 0xFF, 0xFE, -1, UOP_ADD,  1, FL_ZN,   { ENC_6502_ABSX,  ENC_NONE },      "inc", "Increment Memory Absolute,X" },

    { 0xFF, 0xC6, -1, UOP_SUB,  1, FL_ZN,   { ENC_6502_ZP,    ENC_NONE },      "dec", "Decrement Memory Zero Page" },
    { 0xFF, 0xD6, -1, UOP_SUB,  1, FL_ZN,   { ENC_6502_ZPX,   ENC_NONE },      "dec", "Decrement Memory Zero Page,X" },
    { 0xFF, 0xCE, -1, UOP_SUB,  1, FL_ZN,   { ENC_6502_ABS,   ENC_NONE },      "dec", "Decrement Memory Absolute" },
    { 0xFF, 0xDE, -1, UOP_SUB,  1, FL_ZN,   { ENC_6502_ABSX,  ENC_NONE },      "dec", "Decrement Memory Absolute,X" },

    { 0xFF, 0x18, -1, UOP_COPY, 1, FL_C,    { ENC_6502_C_0,   ENC_NONE },      "clc", "Clear Carry Flag" },
    { 0xFF, 0x38, -1, UOP_COPY, 1, FL_C,    { ENC_6502_C_1,   ENC_NONE },      "sec", "Set Carry Flag" },
    { 0xFF, 0x58, -1, UOP_NOP,  1, FL_NONE, { ENC_NONE,       ENC_NONE },      "cli", "Clear Interrupt Disable" },
    { 0xFF, 0x78, -1, UOP_NOP,  1, FL_NONE, { ENC_NONE,       ENC_NONE },      "sei", "Set Interrupt Disable" },
    { 0xFF, 0xB8, -1, UOP_NOP,  1, FL_NONE, { ENC_NONE,       ENC_NONE },      "clv", "Clear Overflow Flag" },
    { 0xFF, 0xD8, -1, UOP_NOP,  1, FL_NONE, { ENC_NONE,       ENC_NONE },      "cld", "Clear Decimal Mode" },
    { 0xFF, 0xF8, -1, UOP_NOP,  1, FL_NONE, { ENC_NONE,       ENC_NONE },      "sed", "Set Decimal Mode" },

    // --- Arithmétique (ADC, SBC) ---
    { 0xFF, 0x69, -1, UOP_ADD,  1, FL_ZNCV, { ENC_6502_A,     ENC_6502_IMM },  "adc", "Add with Carry Immediate" },
    { 0xFF, 0x65, -1, UOP_ADD,  1, FL_ZNCV, { ENC_6502_A,     ENC_6502_ZP },   "adc", "Add with Carry Zero Page" },
    { 0xFF, 0x75, -1, UOP_ADD,  1, FL_ZNCV, { ENC_6502_A,     ENC_6502_ZPX },  "adc", "Add with Carry Zero Page,X" },
    { 0xFF, 0x6D, -1, UOP_ADD,  1, FL_ZNCV, { ENC_6502_A,     ENC_6502_ABS },  "adc", "Add with Carry Absolute" },
    { 0xFF, 0x7D, -1, UOP_ADD,  1, FL_ZNCV, { ENC_6502_A,     ENC_6502_ABSX }, "adc", "Add with Carry Absolute,X" },
    { 0xFF, 0x79, -1, UOP_ADD,  1, FL_ZNCV, { ENC_6502_A,     ENC_6502_ABSY }, "adc", "Add with Carry Absolute,Y" },
    { 0xFF, 0x61, -1, UOP_ADD,  1, FL_ZNCV, { ENC_6502_A,     ENC_6502_INDX }, "adc", "Add with Carry (Indirect,X)" },
    { 0xFF, 0x71, -1, UOP_ADD,  1, FL_ZNCV, { ENC_6502_A,     ENC_6502_INDY }, "adc", "Add with Carry (Indirect),Y" },

    { 0xFF, 0xE9, -1, UOP_SUB,  1, FL_ZNCV, { ENC_6502_A,     ENC_6502_IMM },  "sbc", "Subtract with Carry Immediate" },
    { 0xFF, 0xE5, -1, UOP_SUB,  1, FL_ZNCV, { ENC_6502_A,     ENC_6502_ZP },   "sbc", "Subtract with Carry Zero Page" },
    { 0xFF, 0xF5, -1, UOP_SUB,  1, FL_ZNCV, { ENC_6502_A,     ENC_6502_ZPX },  "sbc", "Subtract with Carry Zero Page,X" },
    { 0xFF, 0xED, -1, UOP_SUB,  1, FL_ZNCV, { ENC_6502_A,     ENC_6502_ABS },  "sbc", "Subtract with Carry Absolute" },
    { 0xFF, 0xFD, -1, UOP_SUB,  1, FL_ZNCV, { ENC_6502_A,     ENC_6502_ABSX }, "sbc", "Subtract with Carry Absolute,X" },
    { 0xFF, 0xF9, -1, UOP_SUB,  1, FL_ZNCV, { ENC_6502_A,     ENC_6502_ABSY }, "sbc", "Subtract with Carry Absolute,Y" },
    { 0xFF, 0xE1, -1, UOP_SUB,  1, FL_ZNCV, { ENC_6502_A,     ENC_6502_INDX }, "sbc", "Subtract with Carry (Indirect,X)" },
    { 0xFF, 0xF1, -1, UOP_SUB,  1, FL_ZNCV, { ENC_6502_A,     ENC_6502_INDY }, "sbc", "Subtract with Carry (Indirect),Y" },
    // --- Logique & Test de bits (AND, ORA, EOR, BIT) ---
    { 0xFF, 0x29, -1, UOP_AND,  1, FL_ZN,   { ENC_6502_A,     ENC_6502_IMM },  "and", "Logical AND Immediate" },
    { 0xFF, 0x25, -1, UOP_AND,  1, FL_ZN,   { ENC_6502_A,     ENC_6502_ZP },   "and", "Logical AND Zero Page" },
    { 0xFF, 0x35, -1, UOP_AND,  1, FL_ZN,   { ENC_6502_A,     ENC_6502_ZPX },  "and", "Logical AND Zero Page,X" },
    { 0xFF, 0x2D, -1, UOP_AND,  1, FL_ZN,   { ENC_6502_A,     ENC_6502_ABS },  "and", "Logical AND Absolute" },
    { 0xFF, 0x3D, -1, UOP_AND,  1, FL_ZN,   { ENC_6502_A,     ENC_6502_ABSX }, "and", "Logical AND Absolute,X" },
    { 0xFF, 0x39, -1, UOP_AND,  1, FL_ZN,   { ENC_6502_A,     ENC_6502_ABSY }, "and", "Logical AND Absolute,Y" },
    { 0xFF, 0x21, -1, UOP_AND,  1, FL_ZN,   { ENC_6502_A,     ENC_6502_INDX }, "and", "Logical AND (Indirect,X)" },
    { 0xFF, 0x31, -1, UOP_AND,  1, FL_ZN,   { ENC_6502_A,     ENC_6502_INDY }, "and", "Logical AND (Indirect),Y" },
    { 0xFF, 0x09, -1, UOP_OR,   1, FL_ZN,   { ENC_6502_A,     ENC_6502_IMM },  "ora", "Logical OR Immediate" },
    { 0xFF, 0x05, -1, UOP_OR,   1, FL_ZN,   { ENC_6502_A,     ENC_6502_ZP },   "ora", "Logical OR Zero Page" },
    { 0xFF, 0x15, -1, UOP_OR,   1, FL_ZN,   { ENC_6502_A,     ENC_6502_ZPX },  "ora", "Logical OR Zero Page,X" },
    { 0xFF, 0x0D, -1, UOP_OR,   1, FL_ZN,   { ENC_6502_A,     ENC_6502_ABS },  "ora", "Logical OR Absolute" },
    { 0xFF, 0x1D, -1, UOP_OR,   1, FL_ZN,   { ENC_6502_A,     ENC_6502_ABSX }, "ora", "Logical OR Absolute,X" },
    { 0xFF, 0x19, -1, UOP_OR,   1, FL_ZN,   { ENC_6502_A,     ENC_6502_ABSY }, "ora", "Logical OR Absolute,Y" },
    { 0xFF, 0x01, -1, UOP_OR,   1, FL_ZN,   { ENC_6502_A,     ENC_6502_INDX }, "ora", "Logical OR (Indirect,X)" },
    { 0xFF, 0x11, -1, UOP_OR,   1, FL_ZN,   { ENC_6502_A,     ENC_6502_INDY }, "ora", "Logical OR (Indirect),Y" },
    { 0xFF, 0x49, -1, UOP_XOR,  1, FL_ZN,   { ENC_6502_A,     ENC_6502_IMM },  "eor", "Exclusive OR Immediate" },
    { 0xFF, 0x45, -1, UOP_XOR,  1, FL_ZN,   { ENC_6502_A,     ENC_6502_ZP },   "eor", "Exclusive OR Zero Page" },
    { 0xFF, 0x55, -1, UOP_XOR,  1, FL_ZN,   { ENC_6502_A,     ENC_6502_ZPX },  "eor", "Exclusive OR Zero Page,X" },
    { 0xFF, 0x4D, -1, UOP_XOR,  1, FL_ZN,   { ENC_6502_A,     ENC_6502_ABS },  "eor", "Exclusive OR Absolute" },
    { 0xFF, 0x5D, -1, UOP_XOR,  1, FL_ZN,   { ENC_6502_A,     ENC_6502_ABSX }, "eor", "Exclusive OR Absolute,X" },
    { 0xFF, 0x59, -1, UOP_XOR,  1, FL_ZN,   { ENC_6502_A,     ENC_6502_ABSY }, "eor", "Exclusive OR Absolute,Y" },
    { 0xFF, 0x41, -1, UOP_XOR,  1, FL_ZN,   { ENC_6502_A,     ENC_6502_INDX }, "eor", "Exclusive OR (Indirect,X)" },
    { 0xFF, 0x51, -1, UOP_XOR,  1, FL_ZN,   { ENC_6502_A,     ENC_6502_INDY }, "eor", "Exclusive OR (Indirect),Y" },
    { 0xFF, 0x24, -1, UOP_TEST, 1, FL_ZN,   { ENC_6502_A,     ENC_6502_ZP },   "bit", "Bit Test Zero Page" },
    { 0xFF, 0x2C, -1, UOP_TEST, 1, FL_ZN,   { ENC_6502_A,     ENC_6502_ABS },  "bit", "Bit Test Absolute" },
    // --- Comparaisons (CMP, CPX, CPY) ---
    { 0xFF, 0xC9, -1, UOP_CMP,  1, FL_ZNC,  { ENC_6502_A,     ENC_6502_IMM },  "cmp", "Compare A Immediate" },
    { 0xFF, 0xC5, -1, UOP_CMP,  1, FL_ZNC,  { ENC_6502_A,     ENC_6502_ZP },   "cmp", "Compare A Zero Page" },
    { 0xFF, 0xD5, -1, UOP_CMP,  1, FL_ZNC,  { ENC_6502_A,     ENC_6502_ZPX },  "cmp", "Compare A Zero Page,X" },
    { 0xFF, 0xCD, -1, UOP_CMP,  1, FL_ZNC,  { ENC_6502_A,     ENC_6502_ABS },  "cmp", "Compare A Absolute" },
    { 0xFF, 0xDD, -1, UOP_CMP,  1, FL_ZNC,  { ENC_6502_A,     ENC_6502_ABSX }, "cmp", "Compare A Absolute,X" },
    { 0xFF, 0xD9, -1, UOP_CMP,  1, FL_ZNC,  { ENC_6502_A,     ENC_6502_ABSY }, "cmp", "Compare A Absolute,Y" },
    { 0xFF, 0xC1, -1, UOP_CMP,  1, FL_ZNC,  { ENC_6502_A,     ENC_6502_INDX }, "cmp", "Compare A (Indirect,X)" },
    { 0xFF, 0xD1, -1, UOP_CMP,  1, FL_ZNC,  { ENC_6502_A,     ENC_6502_INDY }, "cmp", "Compare A (Indirect),Y" },
    { 0xFF, 0xE0, -1, UOP_CMP,  1, FL_ZNC,  { ENC_6502_X,     ENC_6502_IMM },  "cpx", "Compare X Immediate" },
    { 0xFF, 0xE4, -1, UOP_CMP,  1, FL_ZNC,  { ENC_6502_X,     ENC_6502_ZP },   "cpx", "Compare X Zero Page" },
    { 0xFF, 0xEC, -1, UOP_CMP,  1, FL_ZNC,  { ENC_6502_X,     ENC_6502_ABS },  "cpx", "Compare X Absolute" },
    { 0xFF, 0xC0, -1, UOP_CMP,  1, FL_ZNC,  { ENC_6502_Y,     ENC_6502_IMM },  "cpy", "Compare Y Immediate" },
    { 0xFF, 0xC4, -1, UOP_CMP,  1, FL_ZNC,  { ENC_6502_Y,     ENC_6502_ZP },   "cpy", "Compare Y Zero Page" },
    { 0xFF, 0xCC, -1, UOP_CMP,  1, FL_ZNC,  { ENC_6502_Y,     ENC_6502_ABS },  "cpy", "Compare Y Absolute" },
    // --- Décalages & Rotations (ASL, LSR, ROL, ROR) ---
    { 0xFF, 0x0A, -1, UOP_SHL,  1, FL_ZNC,  { ENC_6502_A,     ENC_NONE },      "asl", "Arithmetic Shift Left A" },
    { 0xFF, 0x06, -1, UOP_SHL,  1, FL_ZNC,  { ENC_6502_ZP,    ENC_NONE },      "asl", "Arithmetic Shift Left Zero Page" },
    { 0xFF, 0x16, -1, UOP_SHL,  1, FL_ZNC,  { ENC_6502_ZPX,   ENC_NONE },      "asl", "Arithmetic Shift Left Zero Page,X" },
    { 0xFF, 0x0E, -1, UOP_SHL,  1, FL_ZNC,  { ENC_6502_ABS,   ENC_NONE },      "asl", "Arithmetic Shift Left Absolute" },
    { 0xFF, 0x1E, -1, UOP_SHL,  1, FL_ZNC,  { ENC_6502_ABSX,  ENC_NONE },      "asl", "Arithmetic Shift Left Absolute,X" },
    { 0xFF, 0x4A, -1, UOP_SHR,  1, FL_ZNC,  { ENC_6502_A,     ENC_NONE },      "lsr", "Logical Shift Right A" },
    { 0xFF, 0x46, -1, UOP_SHR,  1, FL_ZNC,  { ENC_6502_ZP,    ENC_NONE },      "lsr", "Logical Shift Right Zero Page" },
    { 0xFF, 0x56, -1, UOP_SHR,  1, FL_ZNC,  { ENC_6502_ZPX,   ENC_NONE },      "lsr", "Logical Shift Right Zero Page,X" },
    { 0xFF, 0x4E, -1, UOP_SHR,  1, FL_ZNC,  { ENC_6502_ABS,   ENC_NONE },      "lsr", "Logical Shift Right Absolute" },
    { 0xFF, 0x5E, -1, UOP_SHR,  1, FL_ZNC,  { ENC_6502_ABSX,  ENC_NONE },      "lsr", "Logical Shift Right Absolute,X" },
    { 0xFF, 0x2A, -1, UOP_SHL,  1, FL_ZNC,  { ENC_6502_A,     ENC_NONE },      "rol", "Rotate Left A" },
    { 0xFF, 0x26, -1, UOP_SHL,  1, FL_ZNC,  { ENC_6502_ZP,    ENC_NONE },      "rol", "Rotate Left Zero Page" },
    { 0xFF, 0x36, -1, UOP_SHL,  1, FL_ZNC,  { ENC_6502_ZPX,   ENC_NONE },      "rol", "Rotate Left Zero Page,X" },
    { 0xFF, 0x2E, -1, UOP_SHL,  1, FL_ZNC,  { ENC_6502_ABS,   ENC_NONE },      "rol", "Rotate Left Absolute" },
    { 0xFF, 0x3E, -1, UOP_SHL,  1, FL_ZNC,  { ENC_6502_ABSX,  ENC_NONE },      "rol", "Rotate Left Absolute,X" },
    { 0xFF, 0x6A, -1, UOP_SHR,  1, FL_ZNC,  { ENC_6502_A,     ENC_NONE },      "ror", "Rotate Right A" },
    { 0xFF, 0x66, -1, UOP_SHR,  1, FL_ZNC,  { ENC_6502_ZP,    ENC_NONE },      "ror", "Rotate Right Zero Page" },
    { 0xFF, 0x76, -1, UOP_SHR,  1, FL_ZNC,  { ENC_6502_ZPX,   ENC_NONE },      "ror", "Rotate Right Zero Page,X" },
    { 0xFF, 0x6E, -1, UOP_SHR,  1, FL_ZNC,  { ENC_6502_ABS,   ENC_NONE },      "ror", "Rotate Right Absolute" },
    { 0xFF, 0x7E, -1, UOP_SHR,  1, FL_ZNC,  { ENC_6502_ABSX,  ENC_NONE },      "ror", "Rotate Right Absolute,X" },
    // =========================================================================
    // OPCODES NON DOCUMENTÉS (Illegal Opcodes MOS 6502)
    // =========================================================================
    { 0xFF, 0xA7, -1, UOP_COPY, 1, FL_ZN,   { ENC_6502_A,     ENC_6502_ZP },   "lax", "[UNDOC] Load A and X (Zero Page)" },
    { 0xFF, 0xAF, -1, UOP_COPY, 1, FL_ZN,   { ENC_6502_A,     ENC_6502_ABS },  "lax", "[UNDOC] Load A and X (Absolute)" },
    { 0xFF, 0x87, -1, UOP_AND,  1, FL_NONE, { ENC_6502_ZP,    ENC_6502_A },    "sax", "[UNDOC] Store A & X (Zero Page)" },
    { 0xFF, 0x8F, -1, UOP_AND,  1, FL_NONE, { ENC_6502_ABS,   ENC_6502_A },    "sax", "[UNDOC] Store A & X (Absolute)" },
    { 0xFF, 0xC7, -1, UOP_CMP,  1, FL_ZNC,  { ENC_6502_ZP,    ENC_6502_A },    "dcp", "[UNDOC] DEC + CMP (Zero Page)" },
    { 0xFF, 0xCF, -1, UOP_CMP,  1, FL_ZNC,  { ENC_6502_ABS,   ENC_6502_A },    "dcp", "[UNDOC] DEC + CMP (Absolute)" },
    { 0xFF, 0xE7, -1, UOP_SUB,  1, FL_ZNCV, { ENC_6502_ZP,    ENC_6502_A },    "isb", "[UNDOC] INC + SBC (Zero Page)" },
    { 0xFF, 0xEF, -1, UOP_SUB,  1, FL_ZNCV, { ENC_6502_ABS,   ENC_6502_A },    "isb", "[UNDOC] INC + SBC (Absolute)" },
    { 0xFF, 0x04, -1, UOP_NOP,  1, FL_NONE, { ENC_6502_ZP,    ENC_NONE },      "dop", "[UNDOC] 2-byte NOP (Zero Page)" },
    { 0xFF, 0x0C, -1, UOP_NOP,  1, FL_NONE, { ENC_6502_ABS,   ENC_NONE },      "top", "[UNDOC] 3-byte NOP (Absolute)" },
    { 0xFF, 0x02, -1, UOP_TRAP, 1, FL_NONE, { ENC_NONE,       ENC_NONE },      "kil", "[UNDOC] Halt / Jam CPU" }
};
enum { LEXICON_6502_COUNT = sizeof(LEXICON_6502) / sizeof(LEXICON_6502[0]) };

const INSTRUCTION_DEF LEXICON_AVR[] = {
    // --- Contrôle & Sauts ---
    { 0xFFFF, 0x0000, -1, UOP_NOP,  1, FL_NONE, { ENC_NONE,      ENC_NONE },   "nop",   "No operation" },
    { 0xFFFF, 0x9508, -1, UOP_RET,  2, FL_NONE, { ENC_NONE,      ENC_NONE },   "ret",   "Return from subroutine" },
    { 0xF000, 0xC000, -1, UOP_JMP,  2, FL_NONE, { ENC_AVR_REL12, ENC_NONE },   "rjmp",  "Relative jump" },
    { 0xF000, 0xD000, -1, UOP_CALL, 2, FL_NONE, { ENC_AVR_REL12, ENC_NONE },   "rcall", "Relative call to subroutine" },
    { 0xFC07, 0xF001, -1, UOP_JE,   2, FL_NONE, { ENC_AVR_REL7,  ENC_NONE },   "breq",  "Branch if equal (Z=1)" },
    { 0xFC07, 0xF401, -1, UOP_JNE,  2, FL_NONE, { ENC_AVR_REL7,  ENC_NONE },   "brne",  "Branch if not equal (Z=0)" },

    // --- Transfert de données ---
    { 0xF000, 0xE000, -1, UOP_COPY, 1, FL_NONE, { ENC_AVR_RD16,  ENC_AVR_K8 }, "ldi",   "Load immediate into r16..r31" },
    { 0xFC00, 0x2C00, -1, UOP_COPY, 1, FL_NONE, { ENC_AVR_RD,    ENC_AVR_RR }, "mov",   "Copy register" },

    // --- Arithmétique & Logique ---
    { 0xFC00, 0x0C00, -1, UOP_ADD,  1, FL_ZNCV, { ENC_AVR_RD,    ENC_AVR_RR }, "add",   "Add without carry" },
    { 0xFC00, 0x1800, -1, UOP_SUB,  1, FL_ZNCV, { ENC_AVR_RD,    ENC_AVR_RR }, "sub",   "Subtract without carry" },
    { 0xF000, 0x5000, -1, UOP_SUB,  1, FL_ZNCV, { ENC_AVR_RD16,  ENC_AVR_K8 }, "subi",  "Subtract immediate" },
    { 0xFC00, 0x2000, -1, UOP_AND,  1, FL_ZN,   { ENC_AVR_RD,    ENC_AVR_RR }, "and",   "Logical AND" },
    { 0xFC00, 0x2800, -1, UOP_OR,   1, FL_ZN,   { ENC_AVR_RD,    ENC_AVR_RR }, "or",    "Logical OR" },
    { 0xFC00, 0x2400, -1, UOP_XOR,  1, FL_ZN,   { ENC_AVR_RD,    ENC_AVR_RR }, "eor",   "Exclusive OR" },
    { 0xFE0F, 0x9403, -1, UOP_ADD,  1, FL_ZNCV, { ENC_AVR_RD,    ENC_NONE },   "inc",   "Increment register" },
    { 0xFE0F, 0x940A, -1, UOP_SUB,  1, FL_ZNCV, { ENC_AVR_RD,    ENC_NONE },   "dec",   "Decrement register" },
    { 0xFC00, 0x1400, -1, UOP_CMP,  1, FL_ZNCV, { ENC_AVR_RD,    ENC_AVR_RR }, "cp",    "Compare registers" },
    { 0xF000, 0x3000, -1, UOP_CMP,  1, FL_ZNCV, { ENC_AVR_RD16,  ENC_AVR_K8 }, "cpi",   "Compare register with immediate" },
    // --- GPIO / Ports d'Entrées-Sorties (DDRB, PORTB, PINB...) ---
    { 0xF800, 0xB000, -1, UOP_COPY, 1, FL_NONE, { ENC_AVR_RD,  ENC_AVR_IO6 },      "in",  "In from I/O location" },
    { 0xF800, 0xB800, -1, UOP_COPY, 1, FL_NONE, { ENC_AVR_IO6, ENC_AVR_RR },       "out", "Out to I/O location" },
    { 0xFF00, 0x9A00, -1, UOP_OR,   1, FL_NONE, { ENC_AVR_IO5, ENC_AVR_BIT3 },     "sbi", "Set bit in I/O register" },
    { 0xFF00, 0x9800, -1, UOP_AND,  1, FL_NONE, { ENC_AVR_IO5, ENC_AVR_BIT3_INV }, "cbi", "Clear bit in I/O register" },
};
enum { LEXICON_AVR_COUNT = sizeof(LEXICON_AVR) / sizeof(LEXICON_AVR[0]) };

// --- Recettes MOS 6502 (Little Endian) ---
// --- Encodeurs implicites (aucun octet lu en mémoire) ---
static void dec_6502_a(DECODE_CTX *c, OPERAND *out) {
    (void)c;
    *out = (OPERAND){ .type = OPER_REG, .base = REG_6502_A, .implicit = true };
}
static void dec_6502_x(DECODE_CTX *c, OPERAND *out) {
    (void)c;
    *out = (OPERAND){ .type = OPER_REG, .base = REG_6502_X, .implicit = true };
}
static void dec_6502_y(DECODE_CTX *c, OPERAND *out) {
    (void)c;
    *out = (OPERAND){ .type = OPER_REG, .base = REG_6502_Y, .implicit = true };
}
static void dec_6502_sr(DECODE_CTX *c, OPERAND *out) {
    (void)c;
    *out = (OPERAND){ .type = OPER_REG, .base = REG_SR, .implicit = true };
}
static void dec_6502_c0(DECODE_CTX *c, OPERAND *out) {
    (void)c;
    *out = (OPERAND){ .type = OPER_IMM, .val = 0, .implicit = true };
}
static void dec_6502_c1(DECODE_CTX *c, OPERAND *out) {
    (void)c;
    *out = (OPERAND){ .type = OPER_IMM, .val = 1, .implicit = true };
}

// --- Encodeurs mémoire & immédiats MOS 6502 (Little Endian) ---
static void dec_6502_imm(DECODE_CTX *c, OPERAND *out) {
    *out = (OPERAND){ .type = OPER_IMM, .val = head_read8(c->head) };
}
static void dec_6502_zp(DECODE_CTX *c, OPERAND *out) {
    *out = (OPERAND){ .type = OPER_ADDR, .val = head_read8(c->head) };
}
static void dec_6502_zpx(DECODE_CTX *c, OPERAND *out) {
    *out = (OPERAND){ .type = OPER_MEM, .base = REG_6502_X, .val = head_read8(c->head) };
}
static void dec_6502_zpy(DECODE_CTX *c, OPERAND *out) {
    *out = (OPERAND){ .type = OPER_MEM, .base = REG_6502_Y, .val = head_read8(c->head) };
}
static void dec_6502_abs(DECODE_CTX *c, OPERAND *out) {
    *out = (OPERAND){ .type = OPER_ADDR, .val = head_read16(c->head) };
}
static void dec_6502_absx(DECODE_CTX *c, OPERAND *out) {
    *out = (OPERAND){ .type = OPER_MEM, .base = REG_6502_X, .val = head_read16(c->head) };
}
static void dec_6502_absy(DECODE_CTX *c, OPERAND *out) {
    *out = (OPERAND){ .type = OPER_MEM, .base = REG_6502_Y, .val = head_read16(c->head) };
}
static void dec_6502_ind(DECODE_CTX *c, OPERAND *out) {
    *out = (OPERAND){ .type = OPER_ADDR, .val = head_read16(c->head) }; // jmp ($xxxx)
}
static void dec_6502_rel(DECODE_CTX *c, OPERAND *out) {
    int8_t disp = (int8_t)head_read8(c->head);
    *out = (OPERAND){ .type = OPER_ADDR, .val = c->head->addr + disp };
}

static void dec_6502_sp(DECODE_CTX *c, OPERAND *out) {
    (void)c;
    // Remplacez REG_6502_S par le nom exact de votre registre SP (ex: REG_6502_SP)
    *out = (OPERAND){ .type = OPER_REG, .base = REG_6502_S, .implicit = true };
}

static void dec_6502_indx(DECODE_CTX *c, OPERAND *out) {
    // ($zp,X) : base = X (ajouté avant déréférencement en Zero Page)
    *out = (OPERAND){ .type = OPER_MEM_IND, .base = REG_6502_X, .index = REG_NONE, .val = head_read8(c->head) };
}

static void dec_6502_indy(DECODE_CTX *c, OPERAND *out) {
    // ($zp),Y : index = Y (ajouté après déréférencement du pointeur)
    *out = (OPERAND){ .type = OPER_MEM_IND, .base = REG_NONE, .index = REG_6502_Y, .val = head_read8(c->head) };
}

// --- Encodeurs AVR (op_word 16 bits) ---
static void dec_avr_rd(DECODE_CTX *c, OPERAND *out) {
    // Rd sur 5 bits : bits [8:4] -> r0..r31
    uint8_t rd = (c->op_word >> 4) & 0x1F;
    *out = (OPERAND){ .type = OPER_REG, .base = REG_AVR_R0 + rd };
}

static void dec_avr_rd16(DECODE_CTX *c, OPERAND *out) {
    // Rd sur 4 bits : bits [7:4] -> r16..r31 (ldi, andi, ori, cpi)
    uint8_t rd = 16 + ((c->op_word >> 4) & 0x0F);
    *out = (OPERAND){ .type = OPER_REG, .base = REG_AVR_R0 + rd };
}

static void dec_avr_rr(DECODE_CTX *c, OPERAND *out) {
    // Rr sur 5 bits éclatés : bit [9] + bits [3:0] -> r0..r31
    uint8_t rr = ((c->op_word >> 5) & 0x10) | (c->op_word & 0x0F);
    *out = (OPERAND){ .type = OPER_REG, .base = REG_AVR_R0 + rr };
}

static void dec_avr_k8(DECODE_CTX *c, OPERAND *out) {
    // Immédiat 8 bits éclaté : bits [11:8] + bits [3:0]
    uint8_t k = ((c->op_word >> 4) & 0xF0) | (c->op_word & 0x0F);
    *out = (OPERAND){ .type = OPER_IMM, .val = k };
}

static void dec_avr_rel12(DECODE_CTX *c, OPERAND *out) {
    // Saut relatif 12 bits signé en mots (rjmp / rcall)
    int16_t disp = (int16_t)(c->op_word & 0x0FFF);
    if (disp & 0x0800) disp |= 0xF000; // Extension de signe 12 -> 16 bits
    *out = (OPERAND){ .type = OPER_ADDR, .val = c->head->addr + (int64_t)disp * 2 };
}

static void dec_avr_rel7(DECODE_CTX *c, OPERAND *out) {
    // Branchement conditionnel 7 bits signé en mots (breq / brne : bits [9:3])
    int8_t disp = (int8_t)((c->op_word >> 3) & 0x7F);
    if (disp & 0x40) disp |= 0x80; // Extension de signe 7 -> 8 bits
    *out = (OPERAND){ .type = OPER_ADDR, .val = c->head->addr + (int64_t)disp * 2 };
}

static void dec_avr_io6(DECODE_CTX *c, OPERAND *out) {
    // in / out : bits [10:9] + bits [3:0] (ports I/O 0x00..0x3F)
    uint8_t io = ((c->op_word >> 5) & 0x30) | (c->op_word & 0x0F);
    *out = (OPERAND){ .type = OPER_ADDR, .val = (uint64_t)(io + 0x20) };
}

static void dec_avr_io5(DECODE_CTX *c, OPERAND *out) {
    // sbi / cbi : bits [7:3] (ports I/O 0x00..0x1F -> DDRB=0x04, PORTB=0x05)
    uint8_t io = (c->op_word >> 3) & 0x1F;
    *out = (OPERAND){ .type = OPER_ADDR, .val = (uint64_t)(io + 0x20) };
}

static void dec_avr_bit3(DECODE_CTX *c, OPERAND *out) {
    uint8_t bit = c->op_word & 0x07;
    *out = (OPERAND){ .type = OPER_IMM, .val = (uint64_t)(1u << bit) }; // Masque prêt pour OR / AND
}

static void dec_avr_bit3_inv(DECODE_CTX *c, OPERAND *out) {
    uint8_t bit = c->op_word & 0x07;
    *out = (OPERAND){ .type = OPER_IMM, .val = (uint64_t)(~(1u << bit) & 0xFF) };
}

// --- Recettes x86_64 ---
static inline bool is_branch_opcode(uint16_t op) {
    return (op == OP_JMP || op == OP_JE  || op == OP_JNE ||
            op == OP_JL  || op == OP_JGE || op == OP_JG  ||
            op == OP_JLE || op == UOP_DBRA);
}

static inline bool is_branch_or_call(uint16_t op) {
    return (op == OP_CALL || is_branch_opcode(op));
}

static inline uint8_t x86_reg_id(uint8_t hw_idx, bool is_64bit) {
    return (is_64bit ? REG_RAX : REG_EAX) + (hw_idx & 0x0F);
}

static void dec_modrm_reg(DECODE_CTX *c, OPERAND *out) { *out = c->modrm_reg; }
static void dec_modrm_rm(DECODE_CTX *c, OPERAND *out)  { *out = c->modrm_rm; }

static void dec_op_reg(DECODE_CTX *c, OPERAND *out) {
    uint8_t r = (c->op_word & 0x07) | ((c->rex & 1) ? 8 : 0);
    *out = (OPERAND){ .type = OPER_REG, .base = x86_reg_id(r, true) };
}

static void dec_op_reg_var(DECODE_CTX *c, OPERAND *out) {
    uint8_t r = (c->op_word & 0x07) | ((c->rex & 1) ? 8 : 0);
    *out = (OPERAND){ .type = OPER_REG, .base = x86_reg_id(r, (c->rex & 0x08) != 0) };
}

static void dec_imm8(DECODE_CTX *c, OPERAND *out) {
    *out = (OPERAND){ .type = OPER_IMM, .val = (int8_t)head_read8(c->head) };
}

static void dec_imm32(DECODE_CTX *c, OPERAND *out) {
    *out = (OPERAND){ .type = OPER_IMM, .val = (int32_t)head_read32(c->head) };
}

static void dec_imm32_64(DECODE_CTX *c, OPERAND *out) {
    bool is_64 = (c->rex & 0x08) != 0;
    *out = (OPERAND){ .type = OPER_IMM, .val = is_64 ? (int64_t)head_read64(c->head) : (int64_t)head_read32(c->head) };
}

static void dec_rel8(DECODE_CTX *c, OPERAND *out) {
    int8_t rel = (int8_t)head_read8(c->head);
    *out = (OPERAND){ .type = OPER_ADDR, .val = (int64_t)(c->head->addr + rel) };
}

static void dec_rel32(DECODE_CTX *c, OPERAND *out) {
    int32_t rel = (int32_t)head_read32(c->head);
    *out = (OPERAND){ .type = OPER_ADDR, .val = (int64_t)(c->head->addr + rel) };
}

// --- Recettes Motorola 68000 ---
// Décode un champ <ea> 68000 (mode sur 3 bits + reg sur 3 bits)
// width = taille de l'opérande (1=.b, 2=.w, 4=.l) pour les immédiats #imm
// Retourne le nombre d'octets d'extension lus après le mot d'opcode
int decode_m68k_ea(const uint8_t *ext, uint8_t mode, uint8_t reg, uint8_t width, OPERAND *out) {
    int consumed = 0;
   
    switch (mode) {
        case 0: // Dn : Registre de données (d0..d7)
            *out = (OPERAND){ .type = OPER_REG, .base = REG_D0 + (reg & 7)};
            break;

        case 1: // An : Registre d'adresse (a0..a7/sp)
            *out = (OPERAND){ .type = OPER_REG, .base = REG_A0 + (reg & 7)};
            break;

        case 2: // (An) : Indirect registre d'adresse
            *out = (OPERAND){ .type = OPER_MEM, .base = REG_A0 + (reg & 7)};
            break;

        case 3: // (An)+ : Post-incrément
            *out = (OPERAND){ .type = OPER_MEM_POSTINC, .base = REG_A0 + (reg & 7)};
            break;

        case 4: // -(An) : Pré-décrément
            *out = (OPERAND){ .type = OPER_MEM_PREDEC, .base = REG_A0 + (reg & 7)};
            break;

        case 5: { // d16(An) : Déplacement signé 16 bits
            int16_t disp16 = (int16_t)((*ext << 8) | *(ext + 1));
            consumed = 2;
            *out = (OPERAND){ .type = OPER_MEM, .base = REG_A0 + (reg & 7), .val = disp16};
            break;
        }
        case 6: { // d8(An, Xn.W/L) : Adresse indexée avec déplacement 8 bits signé
            uint16_t brief = (uint16_t)((*ext << 8) | *(ext + 1));
            consumed = 2;

            int8_t disp8 = (int8_t)(brief & 0xFF);
            uint8_t idx_reg = (brief >> 12) & 7;
            uint8_t is_addr_reg = (brief >> 15) & 1; // 0 = Dn, 1 = An
            // uint8_t is_long = (brief >> 11) & 1;  // 0 = .W, 1 = .L (si tu gères la taille de l'index)

            *out = (OPERAND){
                .type  = OPER_MEM,
                .base  = REG_A0 + (reg & 7),
                .index = (is_addr_reg ? REG_A0 : REG_D0) + idx_reg,
                .scale = 1,
                .val   = disp8
            };
            break;
        }
        case 7: // Modes spéciaux selon reg
            if (reg == 0) { // Abs.W (adresse absolue 16 bits signée)
                int16_t abs16 = (int16_t)((*ext << 8) | *(ext + 1));
                consumed = 2;
                *out = (OPERAND){ .type = OPER_ADDR, .val = abs16};
            } else if (reg == 1) { // Abs.L (adresse absolue 32 bits)
                uint32_t abs32 = ((uint32_t)*ext << 24) | ((uint32_t)*(ext + 1) << 16) |
                                 ((uint32_t)*(ext + 2) << 8) | (uint32_t)*(ext + 3);
                consumed = 4;
                *out = (OPERAND){ .type = OPER_ADDR, .val = abs32};
            } else if (reg == 2) { // d16(PC) : Relatif au PC
                int16_t disp16 = (int16_t)((*ext << 8) | *(ext + 1));
                consumed = 2;
                *out = (OPERAND){ .type = OPER_MEM, .base = REG_M68K_PC, .val = disp16};
            } else if (reg == 3) { // d8(PC, Xn.W/L) : Relatif au PC indexé
                uint16_t brief = (uint16_t)((*ext << 8) | *(ext + 1));
                consumed = 2;

                int8_t disp8 = (int8_t)(brief & 0xFF);
                uint8_t idx_reg = (brief >> 12) & 7;
                uint8_t is_addr_reg = (brief >> 15) & 1;

                *out = (OPERAND){
                    .type  = OPER_MEM,
                    .base  = REG_M68K_PC,
                    .index = (is_addr_reg ? REG_A0 : REG_D0) + idx_reg,
                    .scale = 1,
                    .val   = disp8
                };
            }
            else if (reg == 4) { // #imm : Valeur immédiate
                if (width == 4) {
                    uint32_t imm32 = ((uint32_t)*ext << 24) | ((uint32_t)*(ext + 1) << 16) |
                                     ((uint32_t)*(ext + 2) << 8) | (uint32_t)*(ext + 3);
                    consumed = 4;
                    *out = (OPERAND){ .type = OPER_IMM, .val = imm32};
                } else {
                    uint16_t imm16 = (uint16_t)((*ext << 8) | *(ext + 1));
                    consumed = 2;
                    *out = (OPERAND){ .type = OPER_IMM, .val = (width == 1) ? (imm16 & 0xFF) : imm16};
                }
            }
            break;

        default:
            *out = (OPERAND){ .type = OPER_IMM, .val = 0};
            break;
    }

    return consumed;
}

static void dec_m68k_ea_src(DECODE_CTX *c, OPERAND *out) {
    int used = decode_m68k_ea(c->head->next, (c->op_word >> 3) & 7, c->op_word & 7, c->width, out);
    c->head->next += used; c->head->to_read -= used; c->head->addr += used;
}

static void dec_m68k_ea_dst(DECODE_CTX *c, OPERAND *out) {
    int used = decode_m68k_ea(c->head->next, (c->op_word >> 6) & 7, (c->op_word >> 9) & 7, c->width, out);
    c->head->next += used; c->head->to_read -= used; c->head->addr += used;
}

static void dec_m68k_dn(DECODE_CTX *c, OPERAND *out) {
    *out = (OPERAND){ .type = OPER_REG, .base = REG_D0 + ((c->op_word >> 9) & 7) };
}

static void dec_m68k_an(DECODE_CTX *c, OPERAND *out) {
    *out = (OPERAND){ .type = OPER_REG, .base = REG_A0 + ((c->op_word >> 9) & 7) };
}

static void dec_m68k_an_src(DECODE_CTX *c, OPERAND *out) {
    *out = (OPERAND){ .type = OPER_REG, .base = REG_A0 + (c->op_word & 7) };
}

static void dec_m68k_imm8_q(DECODE_CTX *c, OPERAND *out) {
    uint8_t q = (c->op_word >> 9) & 7;
    *out = (OPERAND){ .type = OPER_IMM, .val = (q == 0) ? 8 : q };
}

static void dec_m68k_imm16(DECODE_CTX *c, OPERAND *out) {
    *out = (OPERAND){ .type = OPER_IMM, .val = (int16_t)head_read16(c->head) };
}

static void dec_m68k_moveq(DECODE_CTX *c, OPERAND *out) {
    *out = (OPERAND){ .type = OPER_IMM, .val = (int8_t)(c->op_word & 0xFF) };
}

static void dec_m68k_rel(DECODE_CTX *c, OPERAND *out) {
    int8_t disp8 = (int8_t)(c->op_word & 0xFF);
    if (disp8 == 0) {
        int16_t disp16 = (int16_t)head_read16(c->head);
        *out = (OPERAND){ .type = OPER_ADDR, .val = (int64_t)(c->start_addr + 2 + disp16) };
    } else {
        *out = (OPERAND){ .type = OPER_ADDR, .val = (int64_t)(c->start_addr + 2 + disp8) };
    }
}

static void dec_m68k_imm32(DECODE_CTX *c, OPERAND *out) {
    // Si tu as head_read32(c->head), utilise-le directement :
    uint32_t hi = (uint16_t)head_read16(c->head);
    uint32_t lo = (uint16_t)head_read16(c->head);
    *out = (OPERAND){ .type = OPER_IMM, .val = (hi << 16) | lo };
}

static void dec_m68k_rel16(DECODE_CTX *c, OPERAND *out) {
    uint32_t ext_addr = c->head->addr; 
    int16_t disp = (int16_t)head_read16(c->head);
    *out = (OPERAND){ .type = OPER_ADDR, .val = ext_addr + disp };
}

static void dec_m68k_dn_src(DECODE_CTX *c, OPERAND *out) {
    // Utile pour dbra Dn, <label> où Dn est dans les bits 2..0 (et non 11..9)
    *out = (OPERAND){ .type = OPER_REG, .base = REG_D0 + (c->op_word & 7) };
}

// Masque de registres 16 bits pour MOVEM (ex: 0xFFFE ou 0x7FFF)
static void dec_m68k_regmask(DECODE_CTX *c, OPERAND *out) {
    uint16_t mask = (uint16_t)head_read16(c->head);
    // Si tu as un type OPER_REGMASK, utilise-le ici ; sinon OPER_IMM affiche déjà 0xfffe / 0x7fff proprement
    *out = (OPERAND){ .type = OPER_IMM, .val = mask };
}

// Nombre de décalages immédiat (bits 11..9, où 0 signifie 8) pour LSL/LSR/ASL/ASR
static void dec_m68k_shift_imm(DECODE_CTX *c, OPERAND *out) {
    uint8_t cnt = (c->op_word >> 9) & 7;
    *out = (OPERAND){ .type = OPER_IMM, .val = (cnt == 0) ? 8 : cnt };
}

typedef void (*ParamDecoder)(DECODE_CTX *ctx, OPERAND *out);

const ParamDecoder PARAM_DECODERS[] = {
    [ENC_MODRM_REG]      = dec_modrm_reg,
    [ENC_MODRM_RM]       = dec_modrm_rm,
    [ENC_OP_REG]         = dec_op_reg,
    [ENC_OP_REG_VAR]     = dec_op_reg_var,
    [ENC_IMM8]           = dec_imm8,
    [ENC_IMM32]          = dec_imm32,
    [ENC_IMM32_64]       = dec_imm32_64,
    [ENC_REL8]           = dec_rel8,
    [ENC_REL32]          = dec_rel32,

    // Motorola 68000
    [ENC_M68K_EA_SRC]    = dec_m68k_ea_src,
    [ENC_M68K_EA_DST]    = dec_m68k_ea_dst,
    [ENC_M68K_DN]        = dec_m68k_dn,
    [ENC_M68K_AN]        = dec_m68k_an,
    [ENC_M68K_AN_SRC]    = dec_m68k_an_src,
    [ENC_M68K_IMM8_Q]    = dec_m68k_imm8_q,
    [ENC_M68K_IMM16]     = dec_m68k_imm16,
    [ENC_M68K_MOVEQ]     = dec_m68k_moveq,
    [ENC_M68K_REL]       = dec_m68k_rel,
    [ENC_M68K_IMM32]     = dec_m68k_imm32,
    [ENC_M68K_REL16]     = dec_m68k_rel16,
    [ENC_M68K_DN_SRC]    = dec_m68k_dn_src,
    [ENC_M68K_REGMASK]   = dec_m68k_regmask,
    [ENC_M68K_SHIFT_IMM] = dec_m68k_shift_imm,

    // MOS 6502
    [ENC_6502_A]         = dec_6502_a,
    [ENC_6502_X]         = dec_6502_x,
    [ENC_6502_Y]         = dec_6502_y,
    [ENC_6502_SP]        = dec_6502_sp,
    [ENC_6502_SR]        = dec_6502_sr,
    [ENC_6502_C_0]       = dec_6502_c0,
    [ENC_6502_C_1]       = dec_6502_c1,
    [ENC_6502_IMM]       = dec_6502_imm,
    [ENC_6502_ZP]        = dec_6502_zp,
    [ENC_6502_ZPX]       = dec_6502_zpx,
    [ENC_6502_ZPY]       = dec_6502_zpy,
    [ENC_6502_ABS]       = dec_6502_abs,
    [ENC_6502_ABSX]      = dec_6502_absx,
    [ENC_6502_ABSY]      = dec_6502_absy,
    [ENC_6502_IND]       = dec_6502_ind,
    [ENC_6502_INDX]      = dec_6502_indx,
    [ENC_6502_INDY]      = dec_6502_indy,
    [ENC_6502_REL]       = dec_6502_rel,

    // Arduino AVR
    [ENC_AVR_RD]         = dec_avr_rd,
    [ENC_AVR_RD16]       = dec_avr_rd16,
    [ENC_AVR_RR]         = dec_avr_rr,
    [ENC_AVR_K8]         = dec_avr_k8,
    [ENC_AVR_REL12]      = dec_avr_rel12,
    [ENC_AVR_REL7]       = dec_avr_rel7,
    [ENC_AVR_IO5]        = dec_avr_io5,
    [ENC_AVR_IO6]        = dec_avr_io6,
    [ENC_AVR_BIT3]       = dec_avr_bit3,
    [ENC_AVR_BIT3_INV]   = dec_avr_bit3_inv,
    [ENC_AVR_IO5]   = dec_avr_io5 
    
};

void simplify_flags(Instructions *ir) {
    if (!ir || ir->count == 0) return;

    // 1. Parcourir les CBRANCH et plier les conditions sur les flags
    for (int i = 0; i < (int)ir->count; i++) {
        OPERATION *br = &ir->data[i];
        if (br->op != UOP_CBRANCH) continue;

        VARIABLE cond = br->in0;
        bool negated = false;

        // Déplier un éventuel NOT logique : t = XOR(x, 1)
        // Déplier un éventuel NOT logique : t = XOR(x, 1)
        int def_c = find_last_def(ir, cond, i);
        int temp_slot = (def_c >= 0 && ir->data[def_c].out.space == SPACE_TEMP) ? def_c : -1;

        if (def_c >= 0 && ir->data[def_c].op == UOP_XOR && is_const_val(ir->data[def_c].in1, 1)) {
            negated = !negated;
            cond = ir->data[def_c].in0;
            def_c = find_last_def(ir, cond, def_c);
            if (def_c >= 0 && ir->data[def_c].out.space == SPACE_TEMP) {
                temp_slot = def_c;
            }
        }

        // Déterminer quel pattern de flags est testé :
        // Pattern 1 : Z seul (JE / JNE)
        // Pattern 2 : N ^ V (JL / JGE)
        // Pattern 3 : Z | (N ^ V) (JLE / JG)
        enum { PAT_NONE, PAT_Z, PAT_NV, PAT_Z_OR_NV } pat = PAT_NONE;

        if (is_flag_reg(cond, REG_FLAG_Z)) {
            pat = PAT_Z;
        } else if (def_c >= 0 && ir->data[def_c].op == UOP_XOR) {
            OPERATION *xop = &ir->data[def_c];
            if ((is_flag_reg(xop->in0, REG_FLAG_N) && is_flag_reg(xop->in1, REG_FLAG_V)) ||
                (is_flag_reg(xop->in0, REG_FLAG_V) && is_flag_reg(xop->in1, REG_FLAG_N))) {
                pat = PAT_NV;
            }
        } else if (def_c >= 0 && ir->data[def_c].op == UOP_OR) {
            OPERATION *oop = &ir->data[def_c];
            VARIABLE other = {0};
            if (is_flag_reg(oop->in0, REG_FLAG_Z))      other = oop->in1;
            else if (is_flag_reg(oop->in1, REG_FLAG_Z)) other = oop->in0;

            int def_nv = find_last_def(ir, other, def_c);
            if (def_nv >= 0 && ir->data[def_nv].op == UOP_XOR) {
                OPERATION *xop = &ir->data[def_nv];
                if ((is_flag_reg(xop->in0, REG_FLAG_N) && is_flag_reg(xop->in1, REG_FLAG_V)) ||
                    (is_flag_reg(xop->in0, REG_FLAG_V) && is_flag_reg(xop->in1, REG_FLAG_N))) {
                    pat = PAT_Z_OR_NV;
                }
            }
        }

        if (pat == PAT_NONE) continue;

        // Remonter à l'instruction qui a défini Z (ex: Z = EQ(res, 0))
        int def_z = find_last_def(ir, var_reg(1, REG_FLAG_Z), i);
        if (def_z < 0 || ir->data[def_z].op != UOP_EQ || !is_const_val(ir->data[def_z].in1, 0)) {
            continue;
        }

        VARIABLE tested_res = ir->data[def_z].in0;
        VARIABLE lhs = tested_res;
        VARIABLE rhs = var_const(tested_res.size, 0);
        int origin_idx = def_z;

        // Voir si 'tested_res' provient d'un SUB (CMP/DEC) ou d'un AND x, x (TEST)
        int def_res = find_last_def(ir, tested_res, def_z + 1);
        if (def_res >= 0) {
            OPERATION *rop = &ir->data[def_res];
            if (rop->op == UOP_SUB) {
                lhs = rop->in0;
                rhs = rop->in1;
                origin_idx = def_res;
            } else if (rop->op == UOP_AND && same_var(rop->in0, rop->in1)) {
                // Cas "test ecx, ecx" -> comparaison directe de ecx avec 0
                lhs = rop->in0;
                rhs = var_const(rop->in0.size, 0);
                origin_idx = def_res;
            }
        }

        // Vérifier que lhs et rhs sont toujours valides au moment du saut !
        // (Note : si l'instruction était "dec ecx", ecx contient déjà la valeur décrémentée,
        // donc on compare directement le nouveau ecx avec 0).
        if (!is_var_unmodified(ir, lhs, origin_idx - 1, i) ||
            !is_var_unmodified(ir, rhs, origin_idx - 1, i)) {
            lhs = tested_res;
            rhs = var_const(tested_res.size, 0);
            if (!is_var_unmodified(ir, lhs, def_z, i)) continue;
        }

        // Choisir le nouvel opcode de comparaison haut niveau
        uint8_t new_cmp = UOP_NOP;
        if (pat == PAT_Z)            new_cmp = negated ? UOP_NEQ  : UOP_EQ;
        else if (pat == PAT_NV)      new_cmp = negated ? UOP_SGE  : UOP_SLT;
        else if (pat == PAT_Z_OR_NV) new_cmp = negated ? UOP_SGT  : UOP_SLTE;

        // Remplacer la condition du CBRANCH par une comparaison directe
        // Remplacer la condition du CBRANCH par une comparaison directe
        VARIABLE new_cond = var_temp(1, 250); // temporaire dédié au branchement

        int slot = temp_slot;
        if (slot < 0 && i > 0 && is_any_flag(ir->data[i - 1].out)) {
            slot = i - 1; // Réutilise l'emplacement d'un calcul de flag juste avant (ex: JE direct)
        }

        if (slot >= 0) {
            ir->data[slot].op  = new_cmp;
            ir->data[slot].out = new_cond;
            ir->data[slot].in0 = lhs;
            ir->data[slot].in1 = rhs;

            br->in0 = new_cond; // br->op reste UOP_CBRANCH et br->in1 garde la cible !
        }
    }

    // 2. Dead Code Elimination (DCE) simple sur les flags et temporaires inutilisés
    for (int i = (int)ir->count - 1; i >= 0; i--) {
        OPERATION *op = &ir->data[i];
        if (op->op == UOP_NOP || op->op == UOP_STORE || op->op == UOP_JMP || op->op == UOP_CBRANCH) {
            continue;
        }
        if (op->out.size == 0) continue;

        // Si l'instruction écrit uniquement un flag ou un temporaire
        if (is_any_flag(op->out) || op->out.space == SPACE_TEMP) {
            bool used = false;
            for (int j = i + 1; j < (int)ir->count; j++) {
                if (ir->data[j].op == UOP_NOP) continue;
                if (same_var(ir->data[j].in0, op->out) || same_var(ir->data[j].in1, op->out)) {
                    used = true;
                    break;
                }
                // Si le même flag/temp est réécrit avant d'être lu, cette définition est morte
                if (same_var(ir->data[j].out, op->out)) {
                    break;
                }
            }
            if (!used) {
                op->op = UOP_NOP;
            }
        }
    }
}

/* =========================================================================
 * CONSTRUCTION DES BLOCS DE BASES
 * ========================================================================= */




























/* =========================================================================
 * CONSTRUCTION DES BLOCS DE BASES
 * ========================================================================= */

 


VEC_DEF(uint64_t, AddrList);

static int cmp_u64(const void *a, const void *b) {
    uint64_t va = *(const uint64_t *)a;
    uint64_t vb = *(const uint64_t *)b;
    return (va > vb) - (va < vb);
}

// Trouve l'index d'un bloc à partir de son adresse de départ
static int find_block_by_addr(const BlockList *blocks, uint64_t addr) {
    for (size_t i = 0; i < blocks->count; i++) {
        if (blocks->data[i].start_addr == addr) return (int)i;
    }
    return -1;
}

// Renumérote les temporaires d'une VARIABLE pour éviter les collisions entre instructions d'un même bloc
static VARIABLE remap_temp(VARIABLE v, uint64_t temp_base) {
    if (v.space == SPACE_TEMP) v.data += temp_base;
    return v;
}

/* =========================================================================
 * 2. TABLES DE NOMS SÉPARÉES (Uniquement pour l'affichage)
 * ========================================================================= */
const char *MNEMONIC_NAMES[] = {
    "", "db", "nop", "ret", "push", "pop",
    "mov", "lea", "add", "sub", "and", "or", "xor", "cmp", "test",
    "call", "jmp", "je", "jne", "jg", "jle"
};

/* =========================================================================
 * 3. DÉCODEUR X86_64 NUMÉRIQUE
 * ========================================================================= */


int decode_modrm(const uint8_t *code, uint8_t rex, bool is_64bit, OPERAND *reg_op, OPERAND *rm_op) {
    int offset = 0;
    uint8_t modrm = code[offset++];
    uint8_t mod = (modrm >> 6) & 0x03;
    uint8_t reg = ((modrm >> 3) & 0x07) | ((rex & 0x04) ? 8 : 0);
    uint8_t rm  = (modrm & 0x07)        | ((rex & 0x01) ? 8 : 0);

    *reg_op = (OPERAND){ .type = OPER_REG, .base = x86_reg_id(reg, is_64bit) };

    if (mod == 3) {
        *rm_op = (OPERAND){ .type = OPER_REG, .base = x86_reg_id(rm, is_64bit) };
        return offset;
    }

    OPERAND mem = { .type = OPER_MEM, .scale = 1 };

    if ((rm & 0x07) == 4) {
        uint8_t sib = code[offset++];
        uint8_t scale = 1 << ((sib >> 6) & 0x03);
        uint8_t index = ((sib >> 3) & 0x07) | ((rex & 0x02) ? 8 : 0);
        uint8_t base  = (sib & 0x07)        | ((rex & 0x01) ? 8 : 0);
        mem.base = x86_reg_id(base, true);
        if ((index & 0x07) != 4) {
            mem.index = x86_reg_id(index, true);
            mem.scale = scale;
        }
    } else if (mod == 0 && (rm & 0x07) == 5) {
        mem.base = REG_RIP;
        mem.val  = *(const int32_t *)(code + offset);
        offset += 4;
        *rm_op = mem;
        return offset;
    } else {
        mem.base = x86_reg_id(rm, true);
    }

    if (mod == 1) {
        mem.val = (int8_t)code[offset++];
    } else if (mod == 2) {
        mem.val = *(const int32_t *)(code + offset);
        offset += 4;
    }

    *rm_op = mem;
    return offset;
}

enum { DEF_UNKNOWN = 0xFFFF };

// Cherche un nom de symbole à une adresse donnée dans une section
const char *find_symbol_name(const SymbolVec *syms, uint16_t sec_idx, uint64_t addr) {
    for (size_t i = 0; i < syms->count; i++) {
        if (syms->data[i].section_idx == sec_idx && syms->data[i].address == addr) {
            return syms->data[i].symbol_name;
        }
    }
    return NULL;
}

// Vérifie si une adresse est dans le vecteur de labels
bool has_label(const AddrVec *labels, uint64_t addr) {
    for (size_t i = 0; i < labels->count; i++) {
        if (labels->data[i] == addr) return true;
    }
    return false;
}

// Passe 1 : Collecte toutes les cibles de sauts internes (loc_XXXX)
void collect_labels(const InstructionVec *ivec, const SECTION *section, uint16_t sec_idx, const SymbolVec *syms, AddrVec *labels) {
    for (size_t i = section->depart; i < ivec->count; i++) {
        const INSTRUCTION *ins = &ivec->data[i];
        if (i > section->depart && ins->address == 0) break;

        if (is_branch_opcode(ins->opcode)) {
            for (int k = 0; k < MAX_OPERANDS; k++) {
                if (ins->ops[k].type == OPER_NONE) break;
                if (ins->ops[k].type == OPER_ADDR) {
                    uint64_t target = (uint64_t)ins->ops[k].val;

                    if (target < section->size &&
                        !find_symbol_name(syms, sec_idx, target) &&
                        !has_label(labels, target)) {
                        vec_push(labels, target);
                    }
                }
            }
        }
    }
}

/* =========================================================================
 * 4. MOTEUR D'AFFICHAGE (Croise le vecteur IR et les tables de noms)
 * ========================================================================= */
int print_operand(const OPERAND *op) {
    int col3_len =0;
    
    switch (op->type) {
        case OPER_REG:
            col3_len+=printf("%s", REG_NAMES[op->base]);
            break;
        case OPER_IMM:
            if (op->val < 0) return printf("-0x%llx", (unsigned long long)(-op->val));
            return printf("0x%llx", (unsigned long long)op->val);
        case OPER_MEM_POSTINC:
            return printf("(%s)+", REG_NAMES[op->base]);

        case OPER_MEM_PREDEC:
            return printf("-(%s)", REG_NAMES[op->base]);
        case OPER_ADDR:
            col3_len+=printf("0x%llx", (unsigned long long)op->val);
            break;
        case OPER_MEM:
            col3_len+=printf("[%s", REG_NAMES[op->base]);
            if (op->index != REG_NONE) {
                col3_len+=printf(" + %s", REG_NAMES[op->index]);
                if (op->scale > 1) col3_len+=printf("*%u", op->scale);
            }
            if (op->val > 0)      col3_len+=printf(" + 0x%llx", (unsigned long long)op->val);
            else if (op->val < 0) col3_len+=printf(" - 0x%llx", (unsigned long long)(-op->val));
            col3_len+=printf("]");
            break;
        default:
            break;
    }
    return col3_len;
}

// Affiche un opérande en résolvant les symboles et loc_XXXX sur les sauts/appels
int print_operand_resolved(const OPERAND *op, bool is_target, uint16_t sec_idx,
                            const SymbolVec *syms, const AddrVec *labels) {
    if (op->type == OPER_ADDR && is_target) {
        uint64_t target = (uint64_t)op->val;
        const char *sym_name = find_symbol_name(syms, sec_idx, target);

        if (sym_name) {
            
            return printf("%s", sym_name);
        }
        if (has_label(labels, target)) {
            
            return printf("loc_%04llx", (unsigned long long)target);
        }
    }

    // Sinon affichage standard (registres, immédiats, mémoire)
    return print_operand(op);
}

static const RELOCATOR *find_reloc_in_ins(const RelocVec *relocs, uint16_t sec_idx, const INSTRUCTION *ins) {
    if (!relocs) return NULL;
    for (size_t i = 0; i < relocs->count; i++) {
        const RELOCATOR *r = relocs->data + i;
        if (r->src_section == sec_idx &&
            r->patch_offset >= ins->address &&
            r->patch_offset < ins->address + ins->size) {
            return r;
        }
    }
    return NULL;
}

static void print_variable(VARIABLE v, ARCH_LIFT_INFO arch) {
    switch (v.space) {
        case SPACE_CONST:
            printf("0x%llx:%u", (unsigned long long)v.data, v.size);
            break;

        case SPACE_TEMP:
            printf("t%llu:%u", (unsigned long long)(v.data / 8), v.size);
            break;

        case SPACE_REG: {
            uint16_t slot = (uint16_t)(v.data / 8);

            // 1. Flags universels (slots 20..23)
            if (slot >= VM_FLAG_SLOT && slot <= VM_FLAG_SLOT + 3){
                const char *flag_names[] = { "Z", "N", "C", "V" };
                printf("%s", flag_names[slot - VM_FLAG_SLOT]);
                break;
            }
            

            // 2. Registres CPU recalés à partir de arch.reg_base
            uint16_t reg_id = arch.reg_base + slot;
            if (arch.reg_base == REG_RAX && v.size == 4 && reg_id <= REG_R15) {
                reg_id = REG_EAX + slot; // Affiche eax:4 au lieu de rax:4
            }

            const char *name = (reg_id < REG_COUNT) ? REG_NAMES[reg_id] : "reg";
            printf("%s:%u", name, v.size);
            break;
        }

        case SPACE_RAM:
            printf("RAM[0x%llx]:%u", (unsigned long long)v.data, v.size);
            break;
    }
}
//----------------------------------------------------------------------------------------------------------







//----------------------------------------------------------------------------------------------------------
static const char *UOP_NAMES[] = {
    [UOP_NOP]   = "NOP",   [UOP_COPY]    = "COPY",  [UOP_LOAD] = "LOAD",  [UOP_STORE] = "STORE",
    [UOP_ADD]   = "ADD",   [UOP_SUB]     = "SUB",   [UOP_MUL]  = "MUL",   [UOP_DIV]   = "DIV",
    [UOP_SDIV]  = "SDIV",  [UOP_REM]     = "REM",   [UOP_SREM] = "SREM",  [UOP_AND]   = "AND",
    [UOP_OR]    = "OR",    [UOP_XOR]     = "XOR",   [UOP_SHL]  = "SHL",   [UOP_SHR]   = "SHR",
    [UOP_SAR]   = "SAR",   [UOP_EQ]      = "EQ",    [UOP_LT]   = "LT",    [UOP_SLT]   = "SLT",
    [UOP_JMP]   = "JMP",   [UOP_SCARRY] = "SCARRY", [UOP_SBORROW]   = "SBORROW",  
    [UOP_NEQ] = "NEQ", [UOP_SLTE] = "SLTE", [UOP_SGT] = "SGT", [UOP_SGE] = "SGE",  
};

void print_ir(const Instructions *ir, ARCH_LIFT_INFO arch) {
    for (size_t i = 0; i < ir->count; i++) {
        const OPERATION *op = ir->data + i;
        printf("                                   | "); // Aligné sous la colonne mnémonique

        if (op->op == UOP_STORE) {
            printf("STORE RAM[");
            print_variable(op->in0,arch);
            printf("] = ");
            print_variable(op->in1,arch);
        } else if (op->op == UOP_JMP) {
            printf("JMP ");
            print_variable(op->in0,arch);
        } else if (op->op == UOP_CBRANCH) {
            printf("IF (");
            print_variable(op->in0,arch);
            printf(") GOTO ");
            print_variable(op->in1,arch);
        } else {
            print_variable(op->out,arch);
            printf(" = %s(", UOP_NAMES[op->op]);
            print_variable(op->in0,arch);
            if (op->in1.size > 0) {
                printf(", ");
                print_variable(op->in1,arch);
            }
            printf(")");
        }
        printf("\n");
    }
}

void lift_instruction(const INSTRUCTION *ins, const INSTRUCTION_DEF *lexicon,
                      ARCH_LIFT_INFO arch, Instructions *ir) {
    if (!ins || ins->def_idx == DEF_UNKNOWN || !lexicon) return;
    const INSTRUCTION_DEF *def = &lexicon[ins->def_idx];

    uint8_t width = (def->width > 0) ? def->width : arch.ptr_size;
    // Détection registre 32-bit x86 (eax..r15d)
    const OPERAND *op0 = ins->ops + 0;
    const OPERAND *op1 = ins->ops + 1;
    const OPERAND *op2 = ins->ops + 2;

    if ((op0->type == OPER_REG && op0->base >= REG_EAX && op0->base <= REG_R15D) ||
        (op1->type == OPER_REG && op1->base >= REG_EAX && op1->base <= REG_R15D)) {
        width = 4;
    }

    uint16_t tmp_cnt = 0;
    VARIABLE none = {0}, dst_ea = {0};
    bool is_lea    = (ins->opcode == UOP_LEA);
    bool is_branch = is_branch_or_call(ins->opcode);

    // Lecture 100 % canonique : op0 = dst, op1 = src1, op2 = src2
    VARIABLE dst  = lift_operand(op0, width, arch.ptr_size, true,    is_branch, ir, &tmp_cnt, &dst_ea);
    VARIABLE src1 = lift_operand(op1, width, arch.ptr_size, !is_lea, is_branch, ir, &tmp_cnt, NULL);
    VARIABLE src2 = lift_operand(op2, width, arch.ptr_size, true,    is_branch, ir, &tmp_cnt, NULL);

    VARIABLE flag_z = var_reg(1, REG_FLAG_Z);
    VARIABLE flag_n = var_reg(1, REG_FLAG_N);
    VARIABLE flag_v = var_reg(1, REG_FLAG_V);
    VARIABLE sp     = var_reg(arch.ptr_size, arch.sp_reg);
    VARIABLE res    = none;

    switch (ins->opcode) {
        case UOP_NOP:
        case UOP_DB:
            break;

        case UOP_COPY:
        case UOP_LEA:
            if (def->flags == FL_C) {
                emit_op(ir, UOP_COPY, var_reg(1, REG_FLAG_C), dst, none);
            } else {
                res = src1;
                if (dst_ea.size > 0) emit_op(ir, UOP_STORE, none, dst_ea, src1);
                else                 emit_op(ir, UOP_COPY,  dst,  src1,   none);
            }
            break;

        case UOP_SWAP: {
            VARIABLE hi = var_temp(4, tmp_cnt++), lo = var_temp(4, tmp_cnt++);
            emit_op(ir, UOP_SHL, hi, dst, var_const(4, 16));
            emit_op(ir, UOP_SHR, lo, dst, var_const(4, 16));
            emit_op(ir, UOP_OR,  dst, hi, lo);
            res = dst;
            break;
        }

        case UOP_EXT: {
            uint8_t shift = (width == 2) ? 24 : 16;
            VARIABLE t0 = var_temp(4, tmp_cnt++);
            emit_op(ir, UOP_SHL, t0,  dst, var_const(4, shift));
            emit_op(ir, UOP_SAR, dst, t0,  var_const(4, shift));
            res = dst;
            break;
        }

        case UOP_ADD: case UOP_SUB: case UOP_MUL: case UOP_DIV: case UOP_SDIV:
        case UOP_AND: case UOP_OR:  case UOP_XOR:
        case UOP_SHL: case UOP_SHR: case UOP_SAR: {
            VARIABLE a = (src2.size > 0) ? src1 : dst;
            VARIABLE b = (src2.size > 0) ? src2 : (src1.size > 0 ? src1 : var_const(width, 1));
            res = (dst_ea.size > 0) ? var_temp(width, tmp_cnt++) : dst;

            // Calcul du flag V AVANT que 'res' n'écrase 'a' !
            if (def->flags & FL_V) {
                if (ins->opcode == UOP_ADD)
                    emit_op(ir, UOP_SCARRY,  flag_v, a, b);
                else if (ins->opcode == UOP_SUB)
                    emit_op(ir, UOP_SBORROW, flag_v, a, b);
                else if (ins->opcode == UOP_AND || ins->opcode == UOP_OR || ins->opcode == UOP_XOR)
                    emit_op(ir, UOP_COPY,    flag_v, var_const(1, 0), none);
            }

            emit_op(ir, ins->opcode, res, a, b);
            if (dst_ea.size > 0) emit_op(ir, UOP_STORE, none, dst_ea, res);
            break;
        }

        case UOP_CMP:
        case UOP_TEST: {
            VARIABLE b = (ins->opcode == UOP_TEST && src1.size == 0) ? var_const(width, 0) : src1;
            uint8_t op = (ins->opcode == UOP_TEST && src1.size > 0) ? UOP_AND : UOP_SUB;

            if (def->flags & FL_V) {
                if (op == UOP_SUB) emit_op(ir, UOP_SBORROW, flag_v, dst, b);
                else               emit_op(ir, UOP_COPY,    flag_v, var_const(1, 0), none);
            }

            res = var_temp(width, tmp_cnt++);
            emit_op(ir, op, res, dst, b);
            break;
        }

      

        case UOP_PUSH:
            emit_op(ir, UOP_SUB,   sp,   sp, var_const(arch.ptr_size, arch.ptr_size));
            emit_op(ir, UOP_STORE, none, sp, dst);
            break;

        case UOP_POP:
            emit_op(ir, UOP_LOAD, dst, sp, none);
            emit_op(ir, UOP_ADD,  sp,  sp, var_const(arch.ptr_size, arch.ptr_size));
            break;

        case UOP_JMP:
            emit_op(ir, UOP_JMP, none, dst, none);
            break;

        case UOP_JE:
            emit_op(ir, UOP_CBRANCH, none, flag_z, dst);
            break;

        case UOP_JNE: {
            VARIABLE not_z = var_temp(1, tmp_cnt++);
            emit_op(ir, UOP_XOR, not_z, flag_z, var_const(1, 1));
            emit_op(ir, UOP_CBRANCH, none, not_z, dst);
            break;
        }

        case UOP_JL: {
            VARIABLE n_xor_v = var_temp(1, tmp_cnt++);
            emit_op(ir, UOP_XOR, n_xor_v, flag_n, flag_v);
            emit_op(ir, UOP_CBRANCH, none, n_xor_v, dst);
            break;
        }

        case UOP_JGE: {
            VARIABLE n_xor_v = var_temp(1, tmp_cnt++), ok = var_temp(1, tmp_cnt++);
            emit_op(ir, UOP_XOR, n_xor_v, flag_n, flag_v);
            emit_op(ir, UOP_XOR, ok, n_xor_v, var_const(1, 1));
            emit_op(ir, UOP_CBRANCH, none, ok, dst);
            break;
        }

        case UOP_JG: {
            VARIABLE n_xor_v = var_temp(1, tmp_cnt++), z_or_nv = var_temp(1, tmp_cnt++), ok = var_temp(1, tmp_cnt++);
            emit_op(ir, UOP_XOR, n_xor_v, flag_n, flag_v);
            emit_op(ir, UOP_OR,  z_or_nv, flag_z, n_xor_v);
            emit_op(ir, UOP_XOR, ok,      z_or_nv, var_const(1, 1));
            emit_op(ir, UOP_CBRANCH, none, ok, dst);
            break;
        }

        case UOP_JLE: {
            VARIABLE n_xor_v = var_temp(1, tmp_cnt++), ok = var_temp(1, tmp_cnt++);
            emit_op(ir, UOP_XOR, n_xor_v, flag_n, flag_v);
            emit_op(ir, UOP_OR,  ok, flag_z, n_xor_v);
            emit_op(ir, UOP_CBRANCH, none, ok, dst);
            break;
        }

        case UOP_DBRA: {
            // Après normalisation 68000 : op0 (dst) = cible 0x46, op1 (src1) = compteur d1
            emit_op(ir, UOP_SUB, src1, src1, var_const(2, 1));
            VARIABLE is_end = var_temp(1, tmp_cnt++), loop_ok = var_temp(1, tmp_cnt++);
            emit_op(ir, UOP_EQ,  is_end,  src1, var_const(2, 0xFFFF));
            emit_op(ir, UOP_XOR, loop_ok, is_end, var_const(1, 1));
            emit_op(ir, UOP_CBRANCH, none, loop_ok, dst);
            break;
        }

        case UOP_CALL:
            emit_op(ir, UOP_SUB,   sp,   sp, var_const(arch.ptr_size, arch.ptr_size));
            emit_op(ir, UOP_STORE, none, sp, var_const(arch.ptr_size, ins->address + ins->size));
            emit_op(ir, UOP_JMP,   none, dst, none);
            break;

        case UOP_RET: {
            VARIABLE ret_addr = var_temp(arch.ptr_size, tmp_cnt++);
            emit_op(ir, UOP_LOAD, ret_addr, sp, none);
            emit_op(ir, UOP_ADD,  sp, sp, var_const(arch.ptr_size, arch.ptr_size));
            emit_op(ir, UOP_JMP,  none, ret_addr, none);
            break;
        }
    }

    // Mise à jour universelle des flags selon def->flags !
    if (res.size > 0 && (def->flags & FL_Z)) emit_op(ir, UOP_EQ,  flag_z, res, var_const(width, 0));
    if (res.size > 0 && (def->flags & FL_N)) emit_op(ir, UOP_SLT, flag_n, res, var_const(width, 0));
}

// Helper : retourne vrai si l'opération à l'index `k` est le JMP final d'un UOP_CALL
static bool is_call_jmp(const Instructions *ir, size_t k) {
    if (k < 2 || ir->data[k].op != UOP_JMP) return false;
    return (ir->data[k - 1].op == UOP_STORE && ir->data[k - 2].op == UOP_SUB);
}

// Extrait les paramètres d'une table de sauts x86-64 depuis l'IR d'un bloc se terminant par JMP indirect
static bool extract_x86_jump_table(const Instructions *ir, size_t jmp_idx,
                                   uint64_t *out_table_addr, VARIABLE *out_switch_var,
                                   int *out_case_count, uint64_t *out_default_addr) {
    if (jmp_idx == 0) return false;
    const OPERATION *jmp_op = &ir->data[jmp_idx];
    if (jmp_op->op != UOP_JMP || jmp_op->in0.space != SPACE_TEMP) return false;

    // 1. Remonter le UOP_LOAD qui lit l'adresse cible dans la table : t_target = *(uint64_t *)t_addr
    int load_idx = find_last_def(ir, jmp_op->in0, (int)jmp_idx);
    if (load_idx < 0 || ir->data[load_idx].op != UOP_LOAD) return false;

    VARIABLE addr_var = ir->data[load_idx].in0;
    int add_idx = find_last_def(ir, addr_var, load_idx);
    if (add_idx < 0 || ir->data[add_idx].op != UOP_ADD) return false;

    // L'addition est (index * 8) + table_addr (ou table_addr + (index * 8))
    const OPERATION *add_op = &ir->data[add_idx];
    VARIABLE scaled_var = {0};
    uint64_t table_addr = 0;

    if (add_op->in1.space == SPACE_CONST) {
        table_addr = add_op->in1.data;
        scaled_var = add_op->in0;
    } else if (add_op->in0.space == SPACE_CONST) {
        table_addr = add_op->in0.data;
        scaled_var = add_op->in1;
    } else {
        return false;
    }

    // 2. Remonter la multiplication/shift (index * 8 ou index << 3) pour trouver le registre d'index
    VARIABLE idx_var = scaled_var;
    int scale_idx = find_last_def(ir, scaled_var, add_idx);
    if (scale_idx >= 0 && (ir->data[scale_idx].op == UOP_MUL || ir->data[scale_idx].op == UOP_SHL)) {
        idx_var = ir->data[scale_idx].in0;
    }

    // Si idx_var est une copie de ecx (ex: mov eax, ecx), remonter jusqu'à ecx
    int copy_idx = find_last_def(ir, idx_var, (scale_idx >= 0) ? scale_idx : add_idx);
    if (copy_idx >= 0 && ir->data[copy_idx].op == UOP_COPY && ir->data[copy_idx].in0.space == SPACE_REG) {
        idx_var = ir->data[copy_idx].in0;
    }

    // 3. Chercher un éventuel test de borne (cmp idx_var, MAX; ja default_addr) avant le saut
    int case_count = 0;
    uint64_t default_addr = 0;
    for (int j = (int)jmp_idx - 1; j >= 0; j--) {
        if (ir->data[j].op == UOP_CBRANCH && ir->data[j].in1.space == SPACE_CONST) {
            default_addr = ir->data[j].in1.data;
        }
        if (ir->data[j].op == UOP_SUB && same_var(ir->data[j].in0, idx_var) &&
            ir->data[j].in1.space == SPACE_CONST) {
            case_count = (int)ir->data[j].in1.data + 1; // cmp ecx, 2 -> 3 cases (0, 1, 2)
            break;
        }
    }

    *out_table_addr   = table_addr;
    *out_switch_var   = idx_var;
    *out_case_count   = case_count;
    *out_default_addr = default_addr;
    return (table_addr > 0 && case_count > 0 && case_count <= 256);
}

static uint64_t read_table_entry(const uint8_t *buf, size_t off, uint8_t entry_size, bool big_endian) {
    uint64_t v = 0;
    if (big_endian) {
        for (uint8_t b = 0; b < entry_size; b++) v = (v << 8) | buf[off + b];
    } else {
        for (uint8_t b = 0; b < entry_size; b++) v |= ((uint64_t)buf[off + b]) << (b * 8);
    }
    return v;
}

// Construit le CFG d'une fonction à partir de ses instructions et résout les tables de sauts
BlockList build_cfg(const INSTRUCTION *ins_list, size_t ins_count,
                    const INSTRUCTION_DEF *lexicon, ARCH_LIFT_INFO arch,
                    const uint8_t *sec_bytes, size_t sec_size, uint64_t sec_base, bool big_endian) {
    BlockList blocks = {0};
    if (!ins_list || ins_count == 0) return blocks;

    uint64_t func_start = ins_list->address;
    uint64_t func_end   = ins_list[ins_count - 1].address + ins_list[ins_count - 1].size;

    // 1. Collecte des adresses "leaders" (débuts de blocs)
    AddrList leaders = {0};
    vec_push(&leaders, func_start);

    Instructions tmp_ir = {0};
    Instructions block_ir_preview = {0};

    for (size_t i = 0; i < ins_count; i++) {
        const INSTRUCTION *ins = &ins_list[i];
        uint64_t next_addr = ins->address + ins->size;

        tmp_ir.count = 0;
        lift_instruction(ins, lexicon, arch, &tmp_ir);

        // Conserver un aperçu continu de l'IR pour analyser les tables de sauts en Passe 1
        uint64_t base_t = block_ir_preview.count * 16;
        for (size_t k = 0; k < tmp_ir.count; k++) {
            OPERATION op = tmp_ir.data[k];
            op.out = remap_temp(op.out, base_t);
            op.in0 = remap_temp(op.in0, base_t);
            op.in1 = remap_temp(op.in1, base_t);
            vec_push(&block_ir_preview, op);
        }

        for (size_t k = 0; k < tmp_ir.count; k++) {
            const OPERATION *op = &tmp_ir.data[k];
            if (op->op == UOP_CBRANCH || (op->op == UOP_JMP && !is_call_jmp(&tmp_ir, k))) {
                VARIABLE target = (op->op == UOP_JMP) ? op->in0 : op->in1;
                if (target.space == SPACE_CONST && target.data >= func_start && target.data < func_end) {
                    vec_push(&leaders, target.data);
                } else if (op->op == UOP_JMP && target.space != SPACE_CONST && sec_bytes != NULL) {
                    // Saut indirect : tenter d'extraire une table de sauts (switch / case)
                    uint64_t tbl_addr = 0, def_addr = 0;
                    VARIABLE sw_var = {0};
                    int cnt = 0;
                    if (extract_x86_jump_table(&block_ir_preview, block_ir_preview.count - 1,
                                               &tbl_addr, &sw_var, &cnt, &def_addr)) {
                        if (def_addr >= func_start && def_addr < func_end) {
                            vec_push(&leaders, def_addr);
                        }
                        uint8_t ptr_sz = arch.ptr_size ? arch.ptr_size : 8;
                        for (int c = 0; c < cnt; c++) {
                            uint64_t entry_off = (tbl_addr - sec_base) + (uint64_t)c * ptr_sz;
                            if (entry_off + ptr_sz <= sec_size) {
                                uint64_t case_target = read_table_entry(sec_bytes, (size_t)entry_off, ptr_sz, big_endian);
                                if (case_target >= func_start && case_target < func_end) {
                                    vec_push(&leaders, case_target);
                                }
                            }
                        }
                        // Marquer le début de la table elle-même comme frontière pour stopper le code avant les données
                        if (tbl_addr > func_start && tbl_addr < func_end) {
                            func_end = tbl_addr;
                        }
                    }
                    if (tbl_addr == 0) {
                        for (size_t r = i + 1; r < ins_count; r++) {
                            if (ins_list[r].opcode == UOP_RET) {
                                uint64_t after_ret = ins_list[r].address + ins_list[r].size;
                                tbl_addr = (after_ret + 7) & ~7ULL;
                                break;
                            }
                        }
                    }
                    if (tbl_addr == 0) {
                        for (size_t r = i + 1; r < ins_count; r++) {
                            if (ins_list[r].opcode == UOP_RET) {
                                uint64_t after_ret = ins_list[r].address + ins_list[r].size;
                                tbl_addr = (after_ret + 7) & ~7ULL;
                                break;
                            }
                        }
                    }
                }
                if (next_addr < func_end) {
                    vec_push(&leaders, next_addr);
                }
            }
        }
    }
    vec_free(&block_ir_preview);

    // Tri et dédoublonnage des leaders
    qsort(leaders.data, leaders.count, sizeof(uint64_t), cmp_u64);
    size_t unique_cnt = 0;
    for (size_t i = 0; i < leaders.count; i++) {
        if ((i == 0 || leaders.data[i] != leaders.data[i - 1]) && leaders.data[i] < func_end) {
            leaders.data[unique_cnt++] = leaders.data[i];
        }
    }
    leaders.count = unique_cnt;

    // 2. Création des blocs de base
    for (size_t b = 0; b < leaders.count; b++) {
        BasicBlock blk = {0};
        blk.start_addr       = leaders.data[b];
        blk.next_fallthrough = -1;
        blk.next_branch      = -1;
        blk.default_target   = -1;
        vec_push(&blocks, blk);
    }
    vec_free(&leaders);

    // 3. Remplissage des blocs avec les micro-opérations IR
    int cur_blk = 0;
    uint64_t temp_base = 0;

    for (size_t i = 0; i < ins_count; i++) {
        const INSTRUCTION *ins = &ins_list[i];
        if (ins->address >= func_end) break; // Ne pas désassembler les données de la table de sauts !

        while (cur_blk + 1 < (int)blocks.count && ins->address >= blocks.data[cur_blk + 1].start_addr) {
            cur_blk++;
            temp_base = 0;
        }

        BasicBlock *blk = &blocks.data[cur_blk];
        blk->end_addr = ins->address + ins->size;

        tmp_ir.count = 0;
        lift_instruction(ins, lexicon, arch, &tmp_ir);

        uint64_t max_tmp = 0;
        for (size_t k = 0; k < tmp_ir.count; k++) {
            OPERATION op = tmp_ir.data[k];
            op.out = remap_temp(op.out, temp_base);
            op.in0 = remap_temp(op.in0, temp_base);
            op.in1 = remap_temp(op.in1, temp_base);

            if (op.out.space == SPACE_TEMP && op.out.data + 1 > max_tmp) max_tmp = op.out.data + 1;
            if (op.in0.space == SPACE_TEMP && op.in0.data + 1 > max_tmp) max_tmp = op.in0.data + 1;
            if (op.in1.space == SPACE_TEMP && op.in1.data + 1 > max_tmp) max_tmp = op.in1.data + 1;

            vec_push(&blk->ir, op);
        }
        temp_base += max_tmp;
    }
    vec_free(&tmp_ir);

    // 4. Liaison des arcs (fallthrough, branch et switch_targets)
    for (size_t b = 0; b < blocks.count; b++) {
        BasicBlock *blk = &blocks.data[b];
        bool ends_with_uncond_jmp = false;

        for (size_t k = 0; k < blk->ir.count; k++) {
            const OPERATION *op = &blk->ir.data[k];
            if (op->op == UOP_JMP && !is_call_jmp(&blk->ir, k)) {
                ends_with_uncond_jmp = true;
                if (op->in0.space == SPACE_CONST) {
                    blk->next_branch = find_block_by_addr(&blocks, op->in0.data);
                } else if (sec_bytes != NULL) {
                    uint64_t tbl_addr = 0, def_addr = 0;
                    VARIABLE sw_var = {0};
                    int cnt = 0;
                    if (extract_x86_jump_table(&blk->ir, k, &tbl_addr, &sw_var, &cnt, &def_addr)) {
                        blk->switch_var     = sw_var;
                        blk->switch_count   = cnt;
                        blk->switch_targets = malloc(sizeof(int) * (size_t)cnt);
                        blk->default_target = (def_addr > 0) ? find_block_by_addr(&blocks, def_addr) : -1;

                        uint8_t ptr_sz = arch.ptr_size ? arch.ptr_size : 8;
                        for (int c = 0; c < cnt; c++) {
                            uint64_t entry_off = (tbl_addr - sec_base) + (uint64_t)c * ptr_sz;
                            uint64_t case_target = (entry_off + ptr_sz <= sec_size)
                                                   ? read_table_entry(sec_bytes, (size_t)entry_off, ptr_sz, big_endian) : 0;
                            blk->switch_targets[c] = find_block_by_addr(&blocks, case_target);
                        }
                    }
                }
            } else if (op->op == UOP_CBRANCH) {
                if (op->in1.space == SPACE_CONST) {
                    blk->next_branch = find_block_by_addr(&blocks, op->in1.data);
                }
            }
        }

        if (!ends_with_uncond_jmp && b + 1 < blocks.count) {
            blk->next_fallthrough = (int)(b + 1);
        }
    }

    return blocks;
}


typedef enum {
    REG_BLOCK, REG_SEQ, REG_IF, REG_DO_WHILE, REG_WHILE, REG_SWITCH
} RegionType;

typedef struct Region {
    RegionType      type;
    int             block_idx;
    OPERATION       cond_op;
    bool            negate_cond;
    OPERATION       cond_op2;
    bool            negate_cond2;
    uint8_t         logic_op;
    VARIABLE        switch_var;
    struct Region **case_regions;
    int             case_count;
    struct Region  *default_reg;
    struct Region  *left;
    struct Region  *right;
} Region;

static Region *new_region(RegionType type) {
    Region *r = calloc(1, sizeof(Region));
    r->type = type;
    r->block_idx = -1;
    return r;
}

static Region *build_dream_from_reach(BoolPool *pool, const BlockList *blocks,
                                      int start, int end, BoolExpr **reach) {
    Region *root = NULL;

    for (int b = start; b < end; b++) {
        if (!reach[b] || reach[b]->type == BOOL_FALSE) continue;

        if (reach[b]->type == BOOL_TRUE) {
            Region *blk_reg = new_region(REG_BLOCK);
            blk_reg->block_idx = b;
            reach[b] = bool_const(pool, false);

            if (!root) root = blk_reg;
            else {
                Region *seq = new_region(REG_SEQ);
                seq->left = root; seq->right = blk_reg;
                root = seq;
            }
            continue;
        }

        OPERATION pivot = {0};
        if (!find_first_atom(reach[b], &pivot)) continue;

        // Tableaux locaux sur la pile (plus de calloc/free !)
        BoolExpr *reach_then[512] = {0};
        BoolExpr *reach_else[512] = {0};

        for (int k = b; k < end && k < 512; k++) {
            if (!reach[k] || reach[k]->type == BOOL_FALSE) continue;
            if (reach[k]->type == BOOL_TRUE) break;

            reach_then[k] = bool_restrict(pool, reach[k], pivot, true);
            reach_else[k] = bool_restrict(pool, reach[k], pivot, false);
            reach[k]      = bool_const(pool, false);
        }

        Region *then_reg = build_dream_from_reach(pool, blocks, b, end, reach_then);
        Region *else_reg = build_dream_from_reach(pool, blocks, b, end, reach_else);

        Region *if_reg = new_region(REG_IF);
        if_reg->cond_op     = pivot;
        if_reg->negate_cond = false;
        if_reg->left        = then_reg;
        if_reg->right       = else_reg;

        if (!if_reg->left && if_reg->right) {
            if_reg->left        = if_reg->right;
            if_reg->right       = NULL;
            if_reg->negate_cond = true;
        }

        if (!root) root = if_reg;
        else {
            Region *seq = new_region(REG_SEQ);
            seq->left = root; seq->right = if_reg;
            root = seq;
        }
    }
    return root;
}

Region *structure_dag_dream(const BlockList *blocks, int start, int stop_block) {
    static BoolPool pool;
    bool_pool_init(&pool); // Réinitialise toute la pool en O(1) !

    int end = (stop_block != -1) ? stop_block : (int)blocks->count;
    if (start < 0 || start >= end || end > 512) return NULL;

    BoolExpr *reach[512] = {0};
    compute_reaching_conditions(&pool, blocks, start, end, reach);
    return build_dream_from_reach(&pool, blocks, start, end, reach);
}

// Construit l'arbre structuré entre 'cur' et 'stop_block' (exclus)
// Ajoute `bool *visited` en paramètre de `structure_cfg` :
Region *structure_cfg(const BlockList *blocks, int cur, int stop_block, bool *visited, int depth) {
    if (depth > 256) return NULL;
    if (cur < 0 || cur >= (int)blocks->count || cur == stop_block) return NULL;
    if (visited[cur]) return NULL;

    const BasicBlock *blk = &blocks->data[cur];

    // 1. Détection de TOUTES les boucles multi-blocs dont l'en-tête est `cur`
    // On cherche le bloc le plus éloigné `back_src > cur` qui saute vers `cur`
    int back_src = -1;
    for (int b = (stop_block != -1 ? stop_block - 1 : (int)blocks->count - 1); b > cur; b--) {
        if (!visited[b] && blocks->data[b].next_branch == cur) {
            back_src = b;
            break;
        }
    }

    if (back_src != -1) {
        const BasicBlock *tail = &blocks->data[back_src];
        bool is_infinite = (tail->next_fallthrough == -1);

        visited[cur] = true;
        visited[back_src] = true;

        Region *head_reg = new_region(REG_BLOCK);
        head_reg->block_idx = cur;

        // Cas A : Boucle `while (!cond)` pré-testée (`cur` saute vers la sortie `> back_src`)
        if (is_infinite && blk->next_branch > back_src && blk->next_fallthrough != -1) {
            Region *wh = new_region(REG_WHILE);
            wh->cond_op     = extract_branch_cond(blk);
            wh->negate_cond = true;

            Region *body = structure_cfg(blocks, blk->next_fallthrough, back_src, visited, depth + 1);
            Region *tail_reg = new_region(REG_BLOCK);
            tail_reg->block_idx = back_src;

            if (body) {
                Region *seq_b = new_region(REG_SEQ);
                seq_b->left = body; seq_b->right = tail_reg;
                wh->left = seq_b;
            } else {
                wh->left = tail_reg;
            }

            Region *seq1 = new_region(REG_SEQ);
            seq1->left = head_reg; seq1->right = wh;

            Region *after = structure_cfg(blocks, blk->next_branch, stop_block, visited, depth + 1);
            if (!after) return seq1;
            Region *seq2 = new_region(REG_SEQ);
            seq2->left = seq1; seq2->right = after;
            return seq2;
        }

        // Cas B : Boucle `while (1)` ou `do { ... } while (cond)` multi-blocs
        Region *loop = new_region(is_infinite ? REG_WHILE : REG_DO_WHILE);
        if (is_infinite) {
            loop->cond_op.op  = UOP_NEQ;
            loop->cond_op.in0 = var_const(1, 1);
            loop->cond_op.in1 = var_const(1, 0);
        } else {
            loop->cond_op = extract_branch_cond(tail);
        }

        int next_in_loop = (blk->next_branch != -1 && blk->next_branch > cur && blk->next_branch < back_src)
                           ? blk->next_branch : blk->next_fallthrough;
        Region *mid_body = structure_cfg(blocks, next_in_loop, back_src, visited, depth + 1);
        Region *tail_reg = new_region(REG_BLOCK);
        tail_reg->block_idx = back_src;

        Region *full_body = head_reg;
        if (mid_body) {
            Region *s1 = new_region(REG_SEQ);
            s1->left = full_body; s1->right = mid_body;
            full_body = s1;
        }
        Region *s2 = new_region(REG_SEQ);
        s2->left = full_body; s2->right = tail_reg;
        loop->left = s2;

        int exit_blk = is_infinite ? (back_src + 1) : tail->next_fallthrough;
        Region *after = structure_cfg(blocks, exit_blk, stop_block, visited, depth + 1);
        if (!after) return loop;

        Region *seq = new_region(REG_SEQ);
        seq->left = loop; seq->right = after;
        return seq;
    }

    // Marquer `cur` comme visité et créer son nœud `self`
    visited[cur] = true;
    Region *self = new_region(REG_BLOCK);
    self->block_idx = cur;

    // Cas 1 : Auto-boucle sur un seul bloc (do { ... } while (cond);)
    if (blk->next_branch == cur) {
        bool is_infinite = (blk->next_fallthrough == -1);
        Region *loop = new_region(is_infinite ? REG_WHILE : REG_DO_WHILE);
        if (is_infinite) {
            loop->cond_op.op  = UOP_NEQ;
            loop->cond_op.in0 = var_const(1, 1);
            loop->cond_op.in1 = var_const(1, 0);
        } else {
            loop->cond_op = extract_branch_cond(blk);
        }
        loop->left = self;

        Region *after = structure_cfg(blocks, blk->next_fallthrough, stop_block, visited, depth + 1);
        if (!after) return loop;

        Region *seq = new_region(REG_SEQ);
        seq->left  = loop;
        seq->right = after;
        return seq;
    }
    // Cas 1b : Table de sauts -> switch (switch_var) { case 0: ... default: ... }
    if (blk->switch_count > 0) {
        Region *sw = new_region(REG_SWITCH);
        sw->switch_var   = blk->switch_var;
        sw->case_count   = blk->switch_count;
        sw->case_regions = calloc((size_t)sw->case_count, sizeof(Region *));

        // Le bloc de convergence `merge` est le bloc immédiatement après le dernier `case`
        int max_case_blk = cur;
        for (int c = 0; c < sw->case_count; c++) {
            if (blk->switch_targets[c] > max_case_blk) max_case_blk = blk->switch_targets[c];
        }
        int merge = (max_case_blk + 1 < (int)blocks->count) ? max_case_blk + 1 : stop_block;

        // Structurer chaque case (en s'arrêtant au début du case suivant ou à `merge`)
        for (int c = 0; c < sw->case_count; c++) {
            int target_blk = blk->switch_targets[c];
            int bound = merge;
            for (int other = 0; other < sw->case_count; other++) {
                int ob = blk->switch_targets[other];
                if (ob > target_blk && ob < bound) bound = ob;
            }
            if (blk->default_target > target_blk && blk->default_target < bound) {
                bound = blk->default_target;
            }
            sw->case_regions[c] = structure_cfg(blocks, target_blk, bound, visited, depth + 1);
        }

        if (blk->default_target != -1 && blk->default_target < merge) {
            sw->default_reg = structure_cfg(blocks, blk->default_target, merge, visited, depth + 1);
        }

        Region *seq1 = new_region(REG_SEQ);
        seq1->left = self; seq1->right = sw;

        Region *after = structure_cfg(blocks, merge, stop_block, visited, depth + 1);
        if (!after) return seq1;
        Region *seq2 = new_region(REG_SEQ);
        seq2->left = seq1; seq2->right = after;
        return seq2;
    }
    // Cas 2 : Branchement conditionnel
    if (blk->next_branch != -1 && blk->next_fallthrough != -1) {
        int b_true  = blk->next_branch;
        int b_false = blk->next_fallthrough;
        OPERATION cond = extract_branch_cond(blk);

        // Sous-cas 2-OR / 2-AND : Motif court-circuit à 2 tests consécutifs
        // - Variante A (De Morgan &&) : cur saute à `b_true` si cond1, next_blk saute à `b_true` si cond2 -> corps exécuté si (!cond1 && !cond2)
        // - Variante B (Court-circuit ||) : cur saute à `b_true` si cond1, next_blk saute à `after_blk` si !cond2 -> corps exécuté si (cond1 || cond2)
        if (b_false > cur && b_false < (int)blocks->count && !visited[b_false]) {
            const BasicBlock *next_blk = &blocks->data[b_false];
            bool var_and = (next_blk->next_branch == b_true && next_blk->next_fallthrough > b_false && b_true >= next_blk->next_fallthrough);
            bool var_or  = (next_blk->next_fallthrough == b_true && next_blk->next_branch > b_true);

            if (var_and || var_or) {
                visited[b_false] = true;
                OPERATION cond2 = extract_branch_cond(next_blk);
                int body_start = var_and ? next_blk->next_fallthrough : b_true;
                int after_blk  = var_and ? b_true : next_blk->next_branch;

                Region *if_logic = new_region(REG_IF);
                if_logic->cond_op      = cond;
                if_logic->negate_cond  = var_and ? true  : false;
                if_logic->cond_op2     = cond2;
                if_logic->negate_cond2 = var_and ? true  : true;
                if_logic->logic_op     = var_and ? 1     : 2; // 1 = &&, 2 = ||
                if_logic->left         = structure_cfg(blocks, body_start, after_blk, visited, depth + 1);

                Region *seq1 = new_region(REG_SEQ);
                seq1->left = self; seq1->right = if_logic;

                Region *after = structure_cfg(blocks, after_blk, stop_block, visited, depth + 1);
                if (!after) return seq1;
                Region *seq2 = new_region(REG_SEQ);
                seq2->left = seq1; seq2->right = after;
                return seq2;
            }
        }



        
        
        
        
        
        if (b_true > b_false) {
            int last_inside = b_true - 1;
            const BasicBlock *end_blk = &blocks->data[last_inside];

            // Sous-cas 2a : Boucle while (!cond) { ... }
            if (end_blk->next_fallthrough == -1 && end_blk->next_branch == cur) {
                Region *wh = new_region(REG_WHILE);
                wh->cond_op     = cond;
                wh->negate_cond = true;
                wh->left        = structure_cfg(blocks, b_false, b_true, visited, depth + 1);

                Region *seq1 = new_region(REG_SEQ);
                seq1->left  = self;
                seq1->right = wh;

                Region *after = structure_cfg(blocks, b_true, stop_block, visited, depth + 1);
                if (!after) return seq1;

                Region *seq2 = new_region(REG_SEQ);
                seq2->left  = seq1;
                seq2->right = after;
                return seq2;
            }

            // Sous-cas 2b : if (!cond) { ... } else { ... }
            if (end_blk->next_fallthrough == -1 && end_blk->next_branch > b_true &&
                (stop_block == -1 || end_blk->next_branch <= stop_block)) {
                int merge = end_blk->next_branch;

                Region *if_else = new_region(REG_IF);
                if_else->cond_op     = cond;
                if_else->negate_cond = true;
                if_else->left  = structure_cfg(blocks, b_false, merge, visited, depth + 1);
                if_else->right = structure_cfg(blocks, b_true, merge, visited, depth + 1);

                Region *seq1 = new_region(REG_SEQ);
                seq1->left  = self;
                seq1->right = if_else;

                Region *after = structure_cfg(blocks, merge, stop_block, visited, depth + 1);
                if (!after) return seq1;

                Region *seq2 = new_region(REG_SEQ);
                seq2->left  = seq1;
                seq2->right = after;
                return seq2;
            }

            // Sous-cas 2c : if (!cond) { ... } simple (sans else)
            Region *if_reg = new_region(REG_IF);
            if_reg->cond_op     = cond;
            if_reg->negate_cond = true;
            if_reg->left        = structure_cfg(blocks, b_false, b_true, visited, depth + 1);

            Region *seq1 = new_region(REG_SEQ);
            seq1->left  = self;
            seq1->right = if_reg;

            Region *after = structure_cfg(blocks, b_true, stop_block, visited, depth + 1);
            if (!after) return seq1;

            Region *seq2 = new_region(REG_SEQ);
            seq2->left  = seq1;
            seq2->right = after;
            return seq2;
        }
    }

    // Cas 3 : Suite séquentielle ou saut en avant UNIQUEMENT
    int next = (blk->next_branch != -1) ? blk->next_branch : blk->next_fallthrough;
    if (next <= cur) next = -1;
    if (stop_block != -1 && next >= stop_block) next = -1;
    Region *after = structure_cfg(blocks, next, stop_block, visited, depth + 1);
    if (!after) return self;

    Region *seq = new_region(REG_SEQ);
    seq->left  = self;
    seq->right = after;
    return seq;
}




//----------------------------------------------------------------------------------------------------------







//----------------------------------------------------------------------------------------------------------


// Affiche l'indentation courante
static void print_indent(int indent) {
    for (int i = 0; i < indent; i++) printf("    ");
}

// Formate une VARIABLE en C (registre, constante, temporaire ou déréférencement RAM)
static void print_c_var(VARIABLE v, ARCH_LIFT_INFO arch) {
    if (v.space == SPACE_CONST) {
        if (v.data == 0) printf("0");
        else if (v.data < 16) printf("%llu", (unsigned long long)v.data);
        else printf("0x%llx", (unsigned long long)v.data);
    } else if (v.space == SPACE_REG) {
        uint64_t slot = v.data / 8;

        // 1. Drapeaux universels (slots 36..39)
        if (slot >= VM_FLAG_SLOT && slot <= VM_FLAG_SLOT + 3) {
            printf("%s", REG_NAMES[REG_FLAG_Z + (slot - VM_FLAG_SLOT)]);
            return;
        }

        // 2. Registres x86/x86_64 32 bits (eax..r15d) si taille == 4 et architecture x86
        if (arch.reg_base == REG_RAX && v.size == 4 && slot < 16) {
            printf("%s", REG_NAMES[REG_EAX + slot]);
            return;
        }

        // 3. Tous les autres registres (rax..rip, d0..sr, X/Y/A, r0..sp)
        uint64_t reg_idx = arch.reg_base + slot;
        if (reg_idx < REG_COUNT) printf("%s", REG_NAMES[reg_idx]);
        else printf("reg_%llu", (unsigned long long)slot);
    } else if (v.space == SPACE_TEMP) {
        printf("t%llu", (unsigned long long)v.data);
    } else if (v.space == SPACE_RAM) {
        printf("*(uint%u_t *)0x%llx", v.size * 8, (unsigned long long)v.data);
    }
}

// Affiche une condition (OPERATION de comparaison) en C, avec inversion éventuelle
static void print_c_cond(OPERATION cond, bool negate, ARCH_LIFT_INFO arch) {
    uint8_t op = cond.op;

    // 1. Cas boucle infinie : 1 != 0 -> 1
    if (op == UOP_NEQ && is_const_val(cond.in0, 1) && is_const_val(cond.in1, 0)) {
        printf("1");
        return;
    }

    // 2. Cas drapeau inversé non replié : XOR(Z, 1) -> !Z (ou Z si negate == true)
    if (op == UOP_XOR && is_const_val(cond.in1, 1)) {
        if (!negate) printf("!");
        print_c_var(cond.in0, arch);
        return;
    }

    if (negate) {
        switch (op) {
            case UOP_EQ:   op = UOP_NEQ;  break;
            case UOP_NEQ:  op = UOP_EQ;   break;
            case UOP_SLT:  op = UOP_SGE;  break;
            case UOP_SGE:  op = UOP_SLT;  break;
            case UOP_SLTE: op = UOP_SGT;  break;
            case UOP_SGT:  op = UOP_SLTE; break;
            default: break;
        }
    }

    // Cast signé si comparaison signée
    bool is_signed = (op == UOP_SLT || op == UOP_SGE || op == UOP_SLTE || op == UOP_SGT);
    if (is_signed && cond.in0.space != SPACE_CONST) {
        printf("(int%u_t)", cond.in0.size * 8);
    }
    print_c_var(cond.in0,arch);

    // Cas boucle infinie : 1 != 0 -> 1
    if (op == UOP_NEQ && is_const_val(cond.in0, 1) && is_const_val(cond.in1, 0)) {
        printf("1");
        return;
    }
    // Cas drapeau inversé non replié : XOR(Z, 1) -> !Z
    if (op == UOP_XOR && is_const_val(cond.in1, 1)) {
        printf("!");
        print_c_var(cond.in0, arch);
        return;
    }

    switch (op) {
        case UOP_EQ:   printf(" == "); break;
        case UOP_NEQ:  printf(" != "); break;
        case UOP_LT:
        case UOP_SLT:  printf(" < ");  break;
        case UOP_SGE:  printf(" >= "); break;
        case UOP_SLTE: printf(" <= "); break;
        case UOP_SGT:  printf(" > ");  break;
        default:       printf(" /* op %u */ ", op); break;
    }

    print_c_var(cond.in1,arch);
}

// Compte combien de fois le temporaire `tmp` est lu après `def_idx` (avant d'être éventuellement réécrit)
static int count_temp_uses(const BasicBlock *blk, VARIABLE tmp, size_t def_idx) {
    int uses = 0;
    for (size_t j = def_idx + 1; j < blk->ir.count; j++) {
        const OPERATION *op = &blk->ir.data[j];
        if (op->op == UOP_NOP) continue;
        if (same_var(op->in0, tmp)) uses++;
        if (same_var(op->in1, tmp)) uses++;
        if (same_var(op->out, tmp)) break;
    }
    return uses;
}

// Vérifie qu'un temporaire défini à `def_idx` peut être replié sans danger à `use_idx`
static bool can_fold_temp(const BasicBlock *blk, VARIABLE tmp, size_t def_idx, size_t use_idx) {
    if (count_temp_uses(blk, tmp, def_idx) != 1) return false;
    const OPERATION *def = &blk->ir.data[def_idx];
    // Vérifie que les registres lus par `def` n'ont pas été modifiés entre `def_idx` et `use_idx`
    return is_var_unmodified(&blk->ir, def->in0, (int)def_idx, (int)use_idx) &&
           is_var_unmodified(&blk->ir, def->in1, (int)def_idx, (int)use_idx);
}

// Résout un nom matériel connu pour une adresse absolue ou (base + offset)
static const char *resolve_hw_name(uint64_t addr, ARCH_LIFT_INFO arch) {
    // 1. Amiga Custom Chips ($DFF000..$DFF1FE) et vecteurs 68000
    if (arch.reg_base == REG_D0) {
        if (addr == 0x006c) return "VEC_LEVEL3_VBL";
        if (addr >= 0xdff000 && addr <= 0xdff1fe) {
            switch (addr - 0xdff000) {
                case 0x002: return "DMACONR";
                case 0x004: return "VPOSR";
                case 0x006: return "VHPOSR";
                case 0x00a: return "JOY0DAT";
                case 0x00c: return "JOY1DAT";
                case 0x01c: return "INTENAR";
                case 0x01e: return "INTREQR";
                case 0x080: return "COP1LCH";
                case 0x084: return "COP2LCH";
                case 0x088: return "COPJMP1";
                case 0x096: return "DMACON";
                case 0x09a: return "INTENA";
                case 0x09c: return "INTREQ";
                case 0x09e: return "ADKCON";
                case 0x100: return "BPLCON0";
                case 0x102: return "BPLCON1";
                case 0x180: return "COLOR00";
                case 0x182: return "COLOR01";
            }
        }
    }
    // 2. Registres I/O AVR (ATmega328P / Arduino Uno)
    if (arch.reg_base == REG_AVR_R0) {
        switch (addr) {
            case 0x23: return "PINB";
            case 0x24: return "DDRB";
            case 0x25: return "PORTB";
            case 0x26: return "PINC";
            case 0x27: return "DDRC";
            case 0x28: return "PORTC";
            case 0x29: return "PIND";
            case 0x2a: return "DDRD";
            case 0x2b: return "PORTD";
        }
    }
    return NULL;
}

// Vérifie si un registre (ex: a0) chargé à `def_idx` peut être propagé jusqu'à `use_idx`
static bool can_propagate_reg(const BasicBlock *blk, VARIABLE reg, size_t def_idx, size_t use_idx) {
    if (reg.space != SPACE_REG || is_any_flag(reg)) return false;
    const OPERATION *def = &blk->ir.data[def_idx];

    // Ne jamais propager une auto-modification (ex: d0 = d0 + x) pour éviter la duplication d'expression
    if (same_var(def->out, def->in0) || same_var(def->out, def->in1)) return false;

    if (def->op != UOP_COPY && def->op != UOP_LOAD && def->op != UOP_ADD) return false;
    if (reg.space != SPACE_REG || is_any_flag(reg)) return false;
   

    // On propage uniquement les copies simples (a0 = 0xdff000, a0 = bss_7a3c, a0 = a6 + 8)
    if (def->op != UOP_COPY && def->op != UOP_LOAD && def->op != UOP_ADD) return false;

    // Le registre ne doit pas être lu ni réécrit entre def_idx et use_idx, ni après use_idx
    // (s'il est réécrit juste après use_idx ou en fin de bloc, sa valeur intermédiaire est morte)
    for (size_t j = def_idx + 1; j < use_idx; j++) {
        const OPERATION *op = &blk->ir.data[j];
        if (op->op == UOP_NOP) continue;
        if (same_var(op->out, reg) || same_var(op->in0, reg) || same_var(op->in1, reg)) {
            return false;
        }
    }

    // Vérifier que les sources de `def` (in0, in1) n'ont pas changé entre def_idx et use_idx
    if (!is_var_unmodified(&blk->ir, def->in0, (int)def_idx, (int)use_idx) ||
        !is_var_unmodified(&blk->ir, def->in1, (int)def_idx, (int)use_idx)) {
        return false;
    }

    // Vérifier que `reg` est réécrit plus tard dans le bloc (sinon c'est une sortie du bloc, comme d0 avant ret)
    for (size_t j = use_idx + 1; j < blk->ir.count; j++) {
        const OPERATION *op = &blk->ir.data[j];
        if (op->op == UOP_NOP) continue;
        if (same_var(op->in0, reg) || same_var(op->in1, reg)) return false; // encore lu plus tard
        if (same_var(op->out, reg)) return true; // écrasé plus tard -> propagation sûre !
    }
    return false;
}

static void print_c_expr(VARIABLE v, const BasicBlock *blk, size_t cur_idx,
                         ARCH_LIFT_INFO arch, bool fold_temps);
// Affiche un déréférencement mémoire en détectant les registres hardware, arguments et variables locales
static void print_c_deref(uint8_t size, VARIABLE addr_var, const BasicBlock *blk, size_t cur_idx,
                          ARCH_LIFT_INFO arch, bool fold_temps) {
    // Cas A : Adresse constante directe (ex: *(uint32_t *)0x6c ou *(uint8_t *)0x24)
    if (addr_var.space == SPACE_CONST) {
        const char *hw = resolve_hw_name(addr_var.data, arch);
        if (hw) {
            printf("%s", hw);
            return;
        }
    }

    // Cas B : Adresse calculée via temporaire (ex: a0 + 0x9a, a6 + 8, a4 - 0x7a3c)
    // OU via un registre propagé (ex: a0 = bss_7a3c; *(uint16_t *)a0 -> *(uint16_t *)bss_7a3c)
    if (fold_temps && (addr_var.space == SPACE_TEMP || addr_var.space == SPACE_REG)) {
        int def_idx = find_last_def(&blk->ir, addr_var, (int)cur_idx);
        bool is_foldable = (def_idx >= 0) && (
            (addr_var.space == SPACE_TEMP && can_fold_temp(blk, addr_var, (size_t)def_idx, cur_idx)) ||
            (addr_var.space == SPACE_REG  && can_propagate_reg(blk, addr_var, (size_t)def_idx, cur_idx))
        );

        if (is_foldable) {
            const OPERATION *def = &blk->ir.data[def_idx];
            if (def->op == UOP_ADD && def->in1.space == SPACE_CONST) {
                int64_t off = (int64_t)def->in1.data;

                // 1. Frame pointer (a6 sur 68000, rbp/ebp sur x86) -> arg_X / local_X
                bool is_fp = (arch.reg_base == REG_D0  && def->in0.space == SPACE_REG && def->in0.data == var_reg(4, REG_A6).data) ||
                             (arch.reg_base == REG_RAX && def->in0.space == SPACE_REG && def->in0.data == var_reg(8, REG_RBP).data);
                if (is_fp) {
                    if (off >= 8)     printf("arg_%llx",   (unsigned long long)off);
                    else if (off < 0) printf("local_%llx", (unsigned long long)(-off));
                    else              printf("saved_fp");
                    return;
                }

                // 2. Pointeur de base global Amiga (a4 - 0x7a3c -> bss_7a3c)
                if (arch.reg_base == REG_D0 && def->in0.space == SPACE_REG &&
                    def->in0.data == var_reg(4, REG_A4).data && off < 0) {
                    printf("bss_%llx", (unsigned long long)(-off));
                    return;
                }

                // 3. Base hardware connue dans un registre (ex: a0 = 0xdff000; *(a0 + 0x9a) -> INTENA)
                if (def->in0.space == SPACE_REG && off >= 0) {
                    int reg_def = find_last_def(&blk->ir, def->in0, def_idx);
                    if (reg_def >= 0 && blk->ir.data[reg_def].op == UOP_COPY &&
                        blk->ir.data[reg_def].in0.space == SPACE_CONST) {
                        const char *hw = resolve_hw_name(blk->ir.data[reg_def].in0.data + (uint64_t)off, arch);
                        if (hw) {
                            printf("%s", hw);
                            return;
                        }
                    }
                }
            }
        }
    }

    // Affichage standard *(uintX_t *)expr
    printf("*(uint%u_t *)", size * 8);
    print_c_expr(addr_var, blk, cur_idx, arch, fold_temps);
}


// Affiche une variable ou déplie récursivement son expression (avec gestion des offsets négatifs et registres propagés)
static void print_c_expr(VARIABLE v, const BasicBlock *blk, size_t cur_idx,
                         ARCH_LIFT_INFO arch, bool fold_temps) {
    if (fold_temps && (v.space == SPACE_TEMP || v.space == SPACE_REG)) {
        int def_idx = find_last_def(&blk->ir, v, (int)cur_idx);
        bool is_foldable = (def_idx >= 0) && (
            (v.space == SPACE_TEMP && can_fold_temp(blk, v, (size_t)def_idx, cur_idx)) ||
            (v.space == SPACE_REG  && can_propagate_reg(blk, v, (size_t)def_idx, cur_idx))
        );

        if (is_foldable) {
            const OPERATION *def = &blk->ir.data[def_idx];
            if (def->op == UOP_COPY) {
                print_c_expr(def->in0, blk, (size_t)def_idx, arch, fold_temps);
                return;
            }
            if (def->op == UOP_LOAD) {
                print_c_deref(def->out.size, def->in0, blk, (size_t)def_idx, arch, fold_temps);
                return;
            }
            // Affichage propre des additions avec constante négative : (a4 - 0x7a3c)
            if (def->op == UOP_ADD && def->in1.space == SPACE_CONST && (int64_t)def->in1.data < 0) {
                int64_t neg = -(int64_t)def->in1.data;
                printf("(");
                print_c_expr(def->in0, blk, (size_t)def_idx, arch, fold_temps);
                if (neg < 16) printf(" - %lld)", (long long)neg);
                else          printf(" - 0x%llx)", (unsigned long long)neg);
                return;
            }
            const char *sym = (def->op == UOP_ADD) ? "+" : (def->op == UOP_SUB) ? "-" :
                              (def->op == UOP_MUL) ? "*" : (def->op == UOP_DIV) ? "/" :
                              (def->op == UOP_AND) ? "&" : (def->op == UOP_OR)  ? "|" :
                              (def->op == UOP_XOR) ? "^" : (def->op == UOP_SHL) ? "<<" :
                              (def->op == UOP_SHR) ? ">>" : NULL;
            if (sym) {
                printf("(");
                print_c_expr(def->in0, blk, (size_t)def_idx, arch, fold_temps);
                printf(" %s ", sym);
                print_c_expr(def->in1, blk, (size_t)def_idx, arch, fold_temps);
                printf(")");
                return;
            }
        }
    }
    print_c_var(v, arch);
}

bool fold_temps = true;

// Affiche un appel de fonction C avec ses arguments ABI et son éventuelle valeur de retour
static void print_c_call(const BasicBlock *blk, size_t call_idx, ARCH_LIFT_INFO arch,
                         const SymbolVec *syms, uint16_t sec_idx) {
    const OPERATION *jmp_op = &blk->ir.data[call_idx + 2];

    // 1. Déterminer le registre de retour selon l'architecture
    VARIABLE ret_var = {0};
    if (arch.reg_base == REG_RAX)         ret_var = var_reg(4, REG_EAX);
    else if (arch.reg_base == REG_D0)     ret_var = var_reg(4, REG_D0);
    else if (arch.reg_base == REG_6502_X) ret_var = var_reg(1, REG_6502_A);
    else if (arch.reg_base == REG_AVR_R0) ret_var = var_reg(1, REG_AVR_R24);

    // Vérifier si `ret_var` est lu après l'appel avant d'être écrasé
    bool ret_used = false;
    if (ret_var.size > 0) {
        for (size_t j = call_idx + 3; j < blk->ir.count; j++) {
            const OPERATION *op = &blk->ir.data[j];
            if (op->op == UOP_NOP) continue;
            if (same_var(op->in0, ret_var) || same_var(op->in1, ret_var)) { ret_used = true; break; }
            if (same_var(op->out, ret_var)) break;
        }
    }

    if (ret_used) {
        print_c_var(ret_var, arch);
        printf(" = ");
    }

    // 2. Nom de la fonction appelée
    if (jmp_op->in0.space == SPACE_CONST) {
        const char *callee = find_symbol_name(syms, sec_idx, jmp_op->in0.data);
        if (callee) printf("%s(", callee);
        else        printf("sub_%04llx(", (unsigned long long)jmp_op->in0.data);
    } else {
        printf("((void (*)(void))");
        print_c_expr(jmp_op->in0, blk, call_idx + 2, arch, true);
        printf(")(");
    }

    // 3. Collecter les registres d'arguments ABI écrits dans ce bloc avant l'appel
    // 3. Collecter les registres d'arguments ABI écrits dans ce bloc avant l'appel
    uint16_t abi_regs[4] = {0};
    int abi_count = 0;
    if (arch.reg_base == REG_RAX) {
        abi_regs[0] = REG_ECX; abi_regs[1] = REG_EDX; abi_regs[2] = REG_R8D; abi_regs[3] = REG_R9D;
        abi_count = 4;
    } else if (arch.reg_base == REG_D0) {
        abi_regs[0] = REG_D0; abi_regs[1] = REG_D1; abi_regs[2] = REG_A0; abi_regs[3] = REG_A1;
        abi_count = 4;
    } else if (arch.reg_base == REG_6502_X) {
        abi_regs[0] = REG_6502_A; abi_regs[1] = REG_6502_X; abi_regs[2] = REG_6502_Y;
        abi_count = 3;
    }

    int printed_args = 0;
    uint8_t arg_size = (arch.reg_base == REG_6502_X) ? 1 : 4;
    for (int r = 0; r < abi_count; r++) {
        VARIABLE arg_v = var_reg(arg_size, abi_regs[r]);
        int def_arg = find_last_def(&blk->ir, arg_v, (int)call_idx);
        if (def_arg >= 0) {
            if (printed_args++ > 0) printf(", ");
            print_c_var(arg_v, arch);
        }
    }
    printf(");\n");
}

static void print_c_block_replied(const BasicBlock *blk, int indent, ARCH_LIFT_INFO arch,
            const SymbolVec *syms, uint16_t sec_idx) {
    for (size_t i = 0; i < blk->ir.count; i++) {
        const OPERATION *op = &blk->ir.data[i];
        if (op->op == UOP_NOP || op->op == UOP_CBRANCH) continue;

        // 1. Toujours ignorer le temporaire de comparaison déjà extrait dans le 'if' ou le 'while'
        if (op->out.space == SPACE_TEMP && op->out.data == 250) continue;

        // 2. Si le mode replié est actif, masquer les temporaires intermédiaires utilisés une seule fois
        if (fold_temps && op->out.space == SPACE_TEMP) {
            for (size_t j = i + 1; j < blk->ir.count; j++) {
                if (blk->ir.data[j].op == UOP_NOP) continue;
                if (same_var(blk->ir.data[j].in0, op->out) || same_var(blk->ir.data[j].in1, op->out)) {
                    if (can_fold_temp(blk, op->out, i, j)) goto next_op;
                    break;
                }
            }
        }

        // Détection universelle du motif CALL : sp -= ptr_size; *(sp) = ret_addr; JMP target
        // Détection universelle du motif CALL : sp -= ptr_size; *(sp) = ret_addr; JMP target
        if (op->op == UOP_SUB && i + 2 < blk->ir.count &&
            blk->ir.data[i + 1].op == UOP_STORE &&
            blk->ir.data[i + 2].op == UOP_JMP) {
            print_indent(indent);
            print_c_call(blk, i, arch, syms, sec_idx);
            i += 2;
            continue;
        }
        
        // 3. Détection universelle du motif RET : LOAD(sp); sp += ptr_size; JMP temp
        if (op->op == UOP_LOAD && i + 2 < blk->ir.count &&
            blk->ir.data[i + 1].op == UOP_ADD &&
            blk->ir.data[i + 2].op == UOP_JMP &&
            blk->ir.data[i + 2].in0.space == SPACE_TEMP) {
            print_indent(indent);
            const char *ret_reg = (arch.reg_base == REG_RAX) ? "eax" : REG_NAMES[arch.reg_base];
            printf("return %s;\n", ret_reg);
            i += 2;
            continue;
        }

        // 4. Simplification idiomatique : eax = XOR(eax, eax) -> eax = 0;
        if (op->op == UOP_XOR && same_var(op->in0, op->in1)) {
            print_indent(indent);
            print_c_var(op->out, arch);
            printf(" = 0;\n");
            continue;
        }

        print_indent(indent);
        switch (op->op) {
            case UOP_COPY:
                print_c_var(op->out, arch); printf(" = ");
                print_c_expr(op->in0, blk, i, arch, fold_temps); printf(";\n");
                break;
            case UOP_LOAD:
                print_c_var(op->out, arch); printf(" = ");
                print_c_deref(op->out.size, op->in0, blk, i, arch, fold_temps);
                printf(";\n");
                break;
            case UOP_STORE: {
                uint8_t st_size = (op->in1.size > 0) ? op->in1.size : ((op->out.size > 0) ? op->out.size : 2);
                print_c_deref(st_size, op->in0, blk, i, arch, fold_temps);
                printf(" = ");
                print_c_expr(op->in1, blk, i, arch, fold_temps);
                printf(";\n");
                break;
            }
            case UOP_ADD: case UOP_SUB: case UOP_MUL: case UOP_DIV:
            case UOP_AND: case UOP_OR:  case UOP_XOR: case UOP_SHL: case UOP_SHR: {
                const char *sym = (op->op == UOP_ADD) ? "+" : (op->op == UOP_SUB) ? "-" :
                                  (op->op == UOP_MUL) ? "*" : (op->op == UOP_DIV) ? "/" :
                                  (op->op == UOP_AND) ? "&" : (op->op == UOP_OR)  ? "|" :
                                  (op->op == UOP_XOR) ? "^" : (op->op == UOP_SHL) ? "<<" : ">>";
                print_c_var(op->out, arch); printf(" = ");
                print_c_expr(op->in0, blk, i, arch, fold_temps);
                printf(" %s ", sym);
                print_c_expr(op->in1, blk, i, arch, fold_temps);
                printf(";\n");
                break;
            }
            case UOP_JMP:
                // Ignorer le JMP s'il est la dernière instruction du bloc (déjà structuré par l'AST)
                if (i + 1 < blk->ir.count && op->in0.space == SPACE_CONST) {
                    printf("goto loc_%04llx;\n", (unsigned long long)op->in0.data);
                }
                break;
            default:
                break;
        }
        next_op:;
    }
}


// Affiche les instructions d'un BasicBlock en C (en ignorant les NOP et la plomberie de saut/ret)
// Affiche les instructions d'un BasicBlock en C (en ignorant les NOP et la plomberie de saut/ret)
static void print_c_block(const BasicBlock *blk, int indent, ARCH_LIFT_INFO arch) {
    for (size_t i = 0; i < blk->ir.count; i++) {
        const OPERATION *op = &blk->ir.data[i];
        if (op->op == UOP_NOP || op->op == UOP_CBRANCH) continue;

        // Ignorer la comparaison de condition déjà extraite dans le 'if' ou le 'while'
        if (op->out.space == SPACE_TEMP && op->out.data == 250) continue;

        // Détection universelle du motif RET : LOAD(sp); sp += ptr_size; JMP temp
        if (op->op == UOP_LOAD && i + 2 < blk->ir.count &&
            blk->ir.data[i + 1].op == UOP_ADD &&
            blk->ir.data[i + 2].op == UOP_JMP &&
            blk->ir.data[i + 2].in0.space == SPACE_TEMP) {
            print_indent(indent);
            const char *ret_reg = (arch.reg_base == REG_RAX) ? "eax" : REG_NAMES[arch.reg_base];
            printf("return %s;\n", ret_reg);
            i += 2;
            continue;
        }

        // Simplification idiomatique : eax = XOR(eax, eax) -> eax = 0;
        if (op->op == UOP_XOR && same_var(op->in0, op->in1)) {
            print_indent(indent);
            print_c_var(op->out, arch);
            printf(" = 0;\n");
            continue;
        }

        print_indent(indent);
        switch (op->op) {
            case UOP_COPY:
                print_c_var(op->out, arch); printf(" = "); print_c_var(op->in0, arch); printf(";\n");
                break;
            case UOP_LOAD:
                print_c_var(op->out, arch); printf(" = *(uint%u_t *)", op->out.size * 8);
                print_c_var(op->in0, arch); printf(";\n");
                break;
            case UOP_STORE:
                printf("*(uint%u_t *)", op->in1.size * 8); print_c_var(op->in0, arch);
                printf(" = "); print_c_var(op->in1, arch); printf(";\n");
                break;
            case UOP_ADD: case UOP_SUB: case UOP_MUL: case UOP_DIV:
            case UOP_AND: case UOP_OR:  case UOP_XOR: case UOP_SHL: case UOP_SHR: {
                const char *sym = (op->op == UOP_ADD) ? "+" : (op->op == UOP_SUB) ? "-" :
                                  (op->op == UOP_MUL) ? "*" : (op->op == UOP_DIV) ? "/" :
                                  (op->op == UOP_AND) ? "&" : (op->op == UOP_OR)  ? "|" :
                                  (op->op == UOP_XOR) ? "^" : (op->op == UOP_SHL) ? "<<" : ">>";
                print_c_var(op->out, arch); printf(" = ");
                print_c_var(op->in0, arch); printf(" %s ", sym); print_c_var(op->in1, arch);
                printf(";\n");
                break;
            }
            case UOP_JMP:
                if (op->in0.space == SPACE_CONST) {
                    printf("goto loc_%04llx;\n", (unsigned long long)op->in0.data);
                }
                break;
            default:
                break;
        }
    }
}

// Parcours récursif de l'AST structuré (Region)
// Parcours récursif de l'AST structuré (Region)
void print_c_ast(const BlockList *blocks, const Region *reg, ARCH_LIFT_INFO arch, int indent,
                const SymbolVec *syms, uint16_t sec_idx) {
    if (!reg) return;

    switch (reg->type) {
        case REG_BLOCK:
            if (reg->block_idx >= 0 && reg->block_idx < (int)blocks->count) {
                print_c_block_replied(&blocks->data[reg->block_idx], indent, arch,syms,sec_idx);
            }
            break;

        case REG_SEQ:
            print_c_ast(blocks, reg->left, arch, indent,syms,sec_idx);
            print_c_ast(blocks, reg->right, arch, indent,syms,sec_idx);
            break;

        case REG_IF:
            print_indent(indent);
            printf("if (");
            if (reg->logic_op != 0) {
                printf("(");
                print_c_cond(reg->cond_op, reg->negate_cond, arch);
                printf(reg->logic_op == 1 ? ") && (" : ") || (");
                print_c_cond(reg->cond_op2, reg->negate_cond2, arch);
                printf(")");
            } else {
                print_c_cond(reg->cond_op, reg->negate_cond, arch);
            }
            printf(") {\n");
            print_c_ast(blocks, reg->left, arch, indent + 1, syms, sec_idx);
            print_indent(indent);
            if (reg->right) {
                printf("} else {\n");
                print_c_ast(blocks, reg->right, arch, indent + 1, syms, sec_idx);
                print_indent(indent);
            }
            printf("}\n");
            break;

        case REG_DO_WHILE:
            print_indent(indent);
            printf("do {\n");
            print_c_ast(blocks, reg->left, arch, indent + 1,syms,sec_idx);
            print_indent(indent);
            printf("} while (");
            print_c_cond(reg->cond_op, reg->negate_cond,arch);
            printf(");\n");
            break;

        case REG_WHILE:
            print_indent(indent);
            printf("while (");
            print_c_cond(reg->cond_op, reg->negate_cond,arch);
            printf(") {\n");
            print_c_ast(blocks, reg->left, arch, indent + 1,syms,sec_idx);
            print_indent(indent);
            printf("}\n");
            break;
        
        case REG_SWITCH:
         print_indent(indent);
         printf("switch (");
         print_c_var(reg->switch_var, arch);
         printf(") {\n");
         for (int c = 0; c < reg->case_count; c++) {
             print_indent(indent + 1);
             printf("case %d:\n", c);
             print_c_ast(blocks, reg->case_regions[c], arch, indent + 2, syms, sec_idx);
             print_indent(indent + 2);
             printf("break;\n");
         }
         if (reg->default_reg) {
             print_indent(indent + 1);
             printf("default:\n");
             print_c_ast(blocks, reg->default_reg, arch, indent + 2, syms, sec_idx);
             print_indent(indent + 2);
             printf("break;\n");
         }
         print_indent(indent);
         printf("}\n");
         break;
    }
}

static void free_region(Region *reg) {
    if (!reg) return;
    free_region(reg->left);
    free_region(reg->right);
    free(reg);
}

static void free_cfg(BlockList *cfg) {
    if (!cfg) return;
    for (size_t i = 0; i < cfg->count; i++) {
        vec_free(&cfg->data[i].ir);
    }
    vec_free(cfg);
}

// Helper : collecte toutes les adresses cibles d'un appel de sous-routine (bsr, jsr, call, rcall)
static void collect_call_targets(const InstructionVec *ivec, const SECTION *section, AddrVec *call_targets) {
    for (size_t i = section->depart; i < ivec->count; i++) {
        const INSTRUCTION *ins = &ivec->data[i];
        if (i > section->depart && ins->address == 0) break;

        if (ins->opcode == UOP_CALL) {
            const OPERAND *op0 = &ins->ops[0];
            if ((op0->type == OPER_ADDR || op0->type == OPER_IMM) && op0->val > 0) {
                uint64_t target = (uint64_t)op0->val;
                if (!has_label(call_targets, target)) {
                    vec_push(call_targets, target);
                }
            }
        }
    }
}

// Élimine les écritures de registres immédiatement écrasées dans le même bloc sans être lues
void eliminate_dead_reg_writes(Instructions *ir, ARCH_LIFT_INFO arch) {
    if (!ir || ir->count == 0) return;

    for (int i = (int)ir->count - 1; i >= 0; i--) {
        OPERATION *op = &ir->data[i];
        if (op->op == UOP_NOP || op->op == UOP_STORE || op->op == UOP_JMP || op->op == UOP_CBRANCH) {
            continue;
        }
        if (op->out.space != SPACE_REG || is_any_flag(op->out)) continue;

        // Ne jamais toucher au pointeur de pile (sp) ni au compteur ordinal (pc)
        if (op->out.data == var_reg(arch.ptr_size, arch.sp_reg).data) continue;

        bool read_before_overwrite = false;
        bool overwritten = false;

        for (size_t j = (size_t)i + 1; j < ir->count; j++) {
            const OPERATION *next = &ir->data[j];
            if (next->op == UOP_NOP) continue;

            // Un saut ou un appel peut lire n'importe quel registre (arguments ABI / retour)
            if (next->op == UOP_JMP || next->op == UOP_CBRANCH) {
                read_before_overwrite = true;
                break;
            }

            if (same_var(next->in0, op->out) || same_var(next->in1, op->out)) {
                read_before_overwrite = true;
                break;
            }

            // Si le même registre est complètement réécrit (sans être lu à cette ligne)
            if (same_var(next->out, op->out)) {
                overwritten = true;
                break;
            }
        }

        if (overwritten && !read_before_overwrite) {
            op->op = UOP_NOP;
        }
    }
}

// Affiche visuellement l'arbre binaire `Region` en ASCII dans la console
void print_region_tree(const BlockList *blocks, const Region *reg, ARCH_LIFT_INFO arch, int depth) {
    if (!reg) return;

    // Indentation visuelle de l'arbre
    for (int i = 0; i < depth; i++) {
        printf(i == depth - 1 ? "  |-- " : "  |   ");
    }

    switch (reg->type) {
        case REG_BLOCK: {
            const BasicBlock *blk = &blocks->data[reg->block_idx];
            printf("[BLOCK #%d] (0x%04llx..0x%04llx, %zu ops)\n",
                   reg->block_idx,
                   (unsigned long long)blk->start_addr,
                   (unsigned long long)blk->end_addr,
                   blk->ir.count);
            break;
        }
        case REG_SEQ:
            printf("[SEQ]\n");
            print_region_tree(blocks, reg->left, arch, depth + 1);
            print_region_tree(blocks, reg->right, arch, depth + 1);
            break;

        case REG_IF:
            printf("[IF] (");
            if (reg->logic_op != 0) {
                printf("(");
                print_c_cond(reg->cond_op, reg->negate_cond, arch);
                printf(reg->logic_op == 1 ? ") && (" : ") || (");
                print_c_cond(reg->cond_op2, reg->negate_cond2, arch);
                printf(")");
            } else {
                print_c_cond(reg->cond_op, reg->negate_cond, arch);
            }
            printf(")\n");
            if (reg->left)  print_region_tree(blocks, reg->left, arch, depth + 1);
            if (reg->right) print_region_tree(blocks, reg->right, arch, depth + 1);
            break;

        case REG_WHILE:
            printf("[WHILE] (");
            print_c_cond(reg->cond_op, reg->negate_cond, arch);
            printf(")\n");
            print_region_tree(blocks, reg->left, arch, depth + 1);
            break;

        case REG_DO_WHILE:
            printf("[DO_WHILE] (");
            print_c_cond(reg->cond_op, reg->negate_cond, arch);
            printf(")\n");
            print_region_tree(blocks, reg->left, arch, depth + 1);
            break;

        case REG_SWITCH:
            printf("[SWITCH] (");
            print_c_var(reg->switch_var, arch);
            printf(", %d cases)\n", reg->case_count);
            for (int c = 0; c < reg->case_count; c++) {
                print_region_tree(blocks, reg->case_regions[c], arch, depth + 1);
            }
            if (reg->default_reg) print_region_tree(blocks, reg->default_reg, arch, depth + 1);
            break;
    }
}

void print_section_disasmV2(const LECTURE_HEAD *head, const uint8_t *sec_bytes, const SECTION *section, uint16_t sec_idx,
                            const RelocVec *tr, const InstructionVec *ivec, const SymbolVec *syms,
                            const INSTRUCTION_DEF *lexicon) {
    (void)tr;
    AddrVec labels = {0};
    AddrVec call_targets = {0};
    collect_labels(ivec, section, sec_idx, syms, &labels);
    collect_call_targets(ivec, section, &call_targets);

    size_t cur_fn_start = section->depart;
    const char *cur_fn_name = NULL;
    char auto_name_buf[32];

    for (size_t i = section->depart; i <= ivec->count; i++) {
        bool is_end = (i == ivec->count) || (i > section->depart && ivec->data[i].address == 0);
        uint64_t addr = (!is_end) ? ivec->data[i].address : 0;
        const char *raw_sym = (!is_end) ? find_symbol_name(syms, sec_idx, addr) : NULL;

        // 1. Déterminer si l'adresse courante est le début d'une nouvelle sous-routine
        bool is_new_func = false;
        const char *detected_name = NULL;

        if (!is_end) {
            if (raw_sym != NULL) {
                bool is_local_label = (*raw_sym == '.') ||
                                      (has_label(&labels, addr) && !has_label(&call_targets, addr)) ||
                                      (strncmp(raw_sym, "local_", 6) == 0) ||
                                      (strncmp(raw_sym, "_loop", 5) == 0) ||
                                      (strncmp(raw_sym, "_skip", 5) == 0);
                if (!is_local_label || i == section->depart) {
                    is_new_func = true;
                    detected_name = raw_sym;
                }
            } else if (has_label(&call_targets, addr)) {
                is_new_func = true;
                snprintf(auto_name_buf, sizeof(auto_name_buf), "sub_%04llx", (unsigned long long)addr);
                detected_name = auto_name_buf;
            }
        }

        // 2. Si fin de section OU nouvelle fonction, on décompile la fonction précédente
        if ((is_end || is_new_func) && cur_fn_name != NULL && i > cur_fn_start) {
            size_t sec_end = (ivec->count > 0)
                             ? (size_t)(ivec->data[ivec->count - 1].address + ivec->data[ivec->count - 1].size)
                             : 0;
            uint64_t sec_base = (ivec->count > section->depart)
                                ? ivec->data[section->depart].address : 0;
            bool is_be = (head->ali.reg_base == REG_D0);

            BlockList cfg = build_cfg(&ivec->data[cur_fn_start], i - cur_fn_start, lexicon, head->ali,
                                      sec_bytes, sec_end, sec_base, is_be);
            for (size_t b = 0; b < cfg.count; b++) {
                simplify_flags(&cfg.data[b].ir);
                eliminate_dead_reg_writes(&cfg.data[b].ir, head->ali);
                simplify_flags(&cfg.data[b].ir);
            }
            bool *visited = calloc(cfg.count, sizeof(bool));
            Region *ast = structure_cfg(&cfg, 0, -1, visited, 0);
            free(visited);
            printf("\n// --- AST Tree: %s ---\n", cur_fn_name);
            print_region_tree(&cfg, ast, head->ali, 0);
            printf("\n// --- Decompiled C: %s ---\n", cur_fn_name);
            if (head->ali.reg_base == REG_RAX) {
                printf("int32_t %s(int32_t ecx, int32_t edx) {\n", cur_fn_name);
            } else if (head->ali.reg_base == REG_D0) {
                printf("int32_t %s(void) {\n", cur_fn_name);
            } else {
                printf("void %s(void) {\n", cur_fn_name);
            }
            print_c_ast(&cfg, ast, head->ali, 1, syms, sec_idx);
            printf("}\n");

            free_region(ast);
            free_cfg(&cfg);
        }

        if (is_end) break;

        // 3. Ouvrir la nouvelle fonction (ou le point d'entrée initial)
        if (is_new_func || (i == section->depart && cur_fn_name == NULL)) {
            cur_fn_start = i;
            if (detected_name) {
                static char current_fn_storage[64];
                snprintf(current_fn_storage, sizeof(current_fn_storage), "%s", detected_name);
                cur_fn_name = current_fn_storage;
            } else {
                cur_fn_name = "entry";
            }
            printf("\n; =============== SUBROUTINE: %s ===============\n", cur_fn_name);
            printf("%s:\n", cur_fn_name);
        }
        // 4. Sinon afficher un label local si un saut interne pointe ici
        else if (has_label(&labels, addr) || raw_sym != NULL) {
            if (raw_sym) printf("%s:\n", raw_sym);
            else         printf("loc_%04llx:\n", (unsigned long long)addr);
        }
    }

    vec_free(&call_targets);
    vec_free(&labels);
}

/// @brief Fais la liste de tous les symboles
/// @param buf Le buffer du fichier décompiler
/// @param symvec Un vecteur des symboles
void parse_symbols(const uint8_t *buf, SymbolVec *symvec) {
    // 1. Cas ELF (.o)
    if (*buf == 0x7F && *(buf + 1) == 'E' && *(buf + 2) == 'L' && *(buf + 3) == 'F') {
        uint64_t shoff     = *(const uint64_t *)(buf + 0x28);
        uint16_t shentsize = *(const uint16_t *)(buf + 0x3A);
        uint16_t shnum     = *(const uint16_t *)(buf + 0x3C);

        for (uint16_t i = 0; i < shnum; i++) {
            const uint8_t *sh = buf + shoff + (size_t)i * shentsize;
            if (*(const uint32_t *)(sh + 4) == 2 /* SHT_SYMTAB */) {
                uint32_t link     = *(const uint32_t *)(sh + 40);
                const uint8_t *str_sh = buf + shoff + (size_t)link * shentsize;
                const char *strtab    = (const char *)(buf + *(const uint64_t *)(str_sh + 0x18));

                const uint8_t *sym = buf + *(const uint64_t *)(sh + 0x18);
                size_t count = *(const uint64_t *)(sh + 0x20) / 24;

                for (size_t j = 0; j < count; j++, sym += 24) {
                    uint8_t info  = *(sym + 4);
                    uint16_t shndx = *(const uint16_t *)(sym + 6);
                    if ((info & 0x0F) == 2 /* STT_FUNC */ && shndx != 0) {
                        SYMBOL s = {
                            .address     = *(const uint64_t *)(sym + 8),
                            .section_idx = shndx
                        };
                        strncpy(s.symbol_name, strtab + *(const uint32_t *)sym, SYM_NAME_LEN - 1);
                        vec_push(symvec, s);
                    }
                }
            }
        }
    }
    // 2. Cas COFF (.obj)
    else if (*(const uint16_t *)buf == 0x8664 || *(const uint16_t *)buf == 0x014C) {
        uint32_t sym_off  = *(const uint32_t *)(buf + 8);
        uint32_t sym_num  = *(const uint32_t *)(buf + 12);
        const uint8_t *sym = buf + sym_off;
        const char *strtab = (const char *)(sym + (size_t)sym_num * 18);

        for (uint32_t i = 0; i < sym_num; i++) {
            const uint8_t *cur = sym + (size_t)i * 18;
            int16_t sec_num    = *(const int16_t *)(cur + 12);
            uint8_t storage    = *(cur + 16);
            uint8_t aux        = *(cur + 17);

            if (sec_num > 0 && (storage == 2 || storage == 3)) {
                SYMBOL s = {
                    .address     = *(const uint32_t *)(cur + 8),
                    .section_idx = (uint16_t)(sec_num - 1)
                };
                if (*(const uint32_t *)cur == 0) {
                    strncpy(s.symbol_name, strtab + *(const uint32_t *)(cur + 4), SYM_NAME_LEN - 1);
                } else {
                    memcpy(s.symbol_name, cur, 8);
                }
                if (*s.symbol_name != '.') vec_push(symvec, s);
            }
            i += aux; // Sauter les symboles auxiliaires
        }
    }
}

static inline uint16_t u16_le(const uint8_t *p) { return (uint16_t)(*p | (*(p + 1) << 8)); }
static inline uint32_t u32_le(const uint8_t *p) { return (uint32_t)(*p | (*(p + 1) << 8) | (*(p + 2) << 16) | (*(p + 3) << 24)); }
static inline uint32_t u32_be(const uint8_t *p) { return (uint32_t)((*p << 24) | (*(p + 1) << 16) | (*(p + 2) << 8) | *(p + 3)); }

// Helper commun pour PE (.exe) et COFF (.obj)
static void parse_coff_section_table(const uint8_t *sec, uint16_t num_secs, SectionVec *svec) {
    for (uint16_t i = 0; i < num_secs; i++, sec += 40) {
        uint32_t virt_size = u32_le(sec + 8);
        uint32_t raw_size  = u32_le(sec + 16);
        SECTION s = {
        .position = u32_le(sec + 20),
        .size     = (virt_size > 0 && virt_size < raw_size) ? virt_size : raw_size
        };
        memcpy(s.section_name, sec, 8);
        vec_push(svec, s);
    }
}

void parse_sections(const uint8_t *buf, size_t fsize, SectionVec *svec,SymbolVec *symvec,RelocVec *relvec) {
    if (!buf || fsize == 0) return;

    uint32_t magic_be = u32_be(buf);

    // 1. ELF (.o / ELF64)
    if (magic_be == 0x7F454C46) {
        uint64_t shoff     = *(const uint64_t *)(buf + 0x28);
        uint16_t shentsize = u16_le(buf + 0x3A);
        uint16_t shnum     = u16_le(buf + 0x3C);
        uint16_t shstrndx  = u16_le(buf + 0x3E);

        const uint8_t *shstr_hdr = buf + shoff + (size_t)shstrndx * shentsize;
        const char *shstrtab     = (const char *)(buf + *(const uint64_t *)(shstr_hdr + 0x18));

        for (uint16_t i = 0; i < shnum; i++) {
            const uint8_t *sh = buf + shoff + (size_t)i * shentsize;
            SECTION s = {
                .position = (size_t)(*(const uint64_t *)(sh + 0x18)),
                .size     = (size_t)(*(const uint64_t *)(sh + 0x20))
            };
            strncpy(s.section_name, shstrtab + u32_le(sh), SEC_NAME_LEN - 1);
            vec_push(svec, s);
        }
    }
    // 2. PE Windows (.exe / .dll) : "MZ" + "PE\0\0"
    else if (u16_le(buf) == 0x5A4D && fsize >= 0x40) {
        uint32_t pe_off = u32_le(buf + 0x3C);
        if (pe_off + 24 <= fsize && u32_le(buf + pe_off) == 0x00004550) {
            uint16_t num_secs = u16_le(buf + pe_off + 6);
            uint16_t opt_size = u16_le(buf + pe_off + 20);
            parse_coff_section_table(buf + pe_off + 24 + opt_size, num_secs, svec);
        }
    }
    // 3. Amiga Hunk (68000) : HUNK_HEADER (0x3F3)
    else if (magic_be == 0x000003F3 || magic_be == 0x000003E7) {
        size_t pos = 4;
        if (magic_be == 0x000003E7) {
            // HUNK_UNIT : sauter le nom de l'unité (longueur en longwords)
            uint32_t ulen = u32_be(buf + pos);
            pos += 4 + (size_t)ulen * 4;
        } else {
            // HUNK_HEADER : sauter les bibliothèques résidentes + table de tailles
            while (pos + 4 <= fsize) {
                uint32_t len = u32_be(buf + pos);
                pos += 4;
                if (len == 0) break;
                pos += (size_t)len * 4;
            }
            uint32_t num_hunks = u32_be(buf + pos);
            pos += 12 + (size_t)num_hunks * 4;
        }

        uint16_t cur_sec_idx = 0; // Avant la boucle while
        // Lecture séquentielle des blocs Hunk
        while (pos + 4 <= fsize) {
            uint32_t hunk_type = u32_be(buf + pos) & 0x3FFFFFFF; // Masque les flags mémoire CHIP/FAST
            pos += 4;

            if (hunk_type == 0x3E9 /* HUNK_CODE */ || hunk_type == 0x3EA /* HUNK_DATA */) {
                uint32_t byte_len = u32_be(buf + pos) * 4;
                pos += 4;
                SECTION s = { .position = pos, .size = byte_len };
                strcpy(s.section_name, (hunk_type == 0x3E9) ? ".text" : ".data");
                vec_push(svec, s);
                cur_sec_idx = (uint16_t)(svec->count - 1);
                pos += byte_len;
            } else if (hunk_type == 0x3EB /* HUNK_BSS */) {
                // Zone mémoire non initialisée : 1 mot de taille (en longwords), 0 octet sur disque
                pos += 4;
            } else if (hunk_type == 0x3EC /* HUNK_RELOC32 */) {
                while (pos + 4 <= fsize) {
                    uint32_t count = u32_be(buf + pos);
                    pos += 4;
                    if (count == 0) break;

                    if (pos + 4 > fsize) break;
                    uint32_t target_hunk = u32_be(buf + pos);
                    pos += 4;

                    for (uint32_t r = 0; r < count && pos + 4 <= fsize; r++) {
                        uint32_t rel_off = u32_be(buf + pos);
                        pos += 4;
                        if (relvec) {
                            RELOCATOR rel = {
                                .src_section  = cur_sec_idx,
                                .patch_offset = (uint64_t)rel_off,
                                .dst_section  = (uint16_t)target_hunk
                            };
                            vec_push(relvec, rel);
                        }
                    }
                }
            } else if (hunk_type == 0x3F0 /* HUNK_SYMBOL */) {
                while (pos + 4 <= fsize) {
                    uint32_t name_len = u32_be(buf + pos);
                    pos += 4;
                    if (name_len == 0) break;

                    size_t byte_name_len = (size_t)name_len * 4;
                    if (pos + byte_name_len + 4 > fsize) break;

                    SYMBOL sym = {
                        .section_idx = cur_sec_idx,
                        .address     = u32_be(buf + pos + byte_name_len)
                    };

                    size_t copy_len = (byte_name_len < SYM_NAME_LEN - 1) ? byte_name_len : (SYM_NAME_LEN - 1);
                    memcpy(sym.symbol_name, buf + pos, copy_len);
                    *(sym.symbol_name + copy_len) = '\0';

                    vec_push(symvec, sym);
                    pos += byte_name_len + 4;
                }
            } else if (hunk_type == 0x3F1 /* HUNK_DEBUG */) {
                // Bloc de debug : 1 mot de longueur (en longwords) suivi des données
                uint32_t dbg_len = u32_be(buf + pos);
                pos += 4 + (size_t)dbg_len * 4;
            } else if (hunk_type == 0x3F2 /* HUNK_END */) {
                // Fin du hunk courant, on passe au suivant
            } else if (hunk_type == 0x3E8 /* HUNK_NAME */ || hunk_type == 0x3F1 /* HUNK_DEBUG */) {
                // Bloc de nom ou de debug : 1 mot de longueur (en longwords) suivi des données
                uint32_t len = u32_be(buf + pos);
                pos += 4 + (size_t)len * 4;
            } else if (hunk_type == 0x3EF /* HUNK_EXT */) {
                // Table des symboles externes / définis dans un fichier .o
                while (pos + 4 <= fsize) {
                    uint32_t ext_hdr = u32_be(buf + pos);
                    pos += 4;
                    if (ext_hdr == 0) break;

                    uint8_t  ext_type = (uint8_t)(ext_hdr >> 24);
                    uint32_t name_len = ext_hdr & 0x00FFFFFF;
                    size_t   byte_name_len = (size_t)name_len * 4;
                    if (pos + byte_name_len > fsize) break;

                    if (ext_type == 1 /* EXT_DEF : symbole défini ici */) {
                        SYMBOL sym = {
                            .section_idx = cur_sec_idx,
                            .address     = u32_be(buf + pos + byte_name_len)
                        };
                        size_t copy_len = (byte_name_len < SYM_NAME_LEN - 1) ? byte_name_len : (SYM_NAME_LEN - 1);
                        memcpy(sym.symbol_name, buf + pos, copy_len);
                        *(sym.symbol_name + copy_len) = '\0';
                        vec_push(symvec, sym);
                        pos += byte_name_len + 4;
                    } else if (ext_type >= 128 /* EXT_REF32 / REF16 / REF8 : références externes */) {
                        pos += byte_name_len;
                        uint32_t ref_count = u32_be(buf + pos);
                        pos += 4 + (size_t)ref_count * 4;
                    } else {
                        pos += byte_name_len + 4;
                    }
                }
            }
            
        }
    }
    // 4. COFF brut (.obj Windows)
    else if (u16_le(buf) == 0x8664 || u16_le(buf) == 0x014C) {
        uint16_t num_secs = u16_le(buf + 2);
        uint16_t opt_size = u16_le(buf + 16);
        parse_coff_section_table(buf + 20 + opt_size, num_secs, svec);
    }else {
        SECTION s = {
            .position = 0,
            .size     = fsize
        };
        strcpy(s.section_name, ".text");
        vec_push(svec, s);
    }
}

// Renvoie le pointeur vers les octets de .text et écrit sa taille dans *out_size
const uint8_t *find_text_section(const uint8_t *buf, size_t *out_size) {
    *out_size = 0;

    // 1. Cas ELF (.o) : Magic 0x7F 'E' 'L' 'F'
    if (*buf == 0x7F && *(buf + 1) == 'E' && *(buf + 2) == 'L' && *(buf + 3) == 'F') {
        uint64_t shoff     = *(const uint64_t *)(buf + 0x28);
        uint16_t shentsize = *(const uint16_t *)(buf + 0x3A);
        uint16_t shnum     = *(const uint16_t *)(buf + 0x3C);
        uint16_t shstrndx  = *(const uint16_t *)(buf + 0x3E);

        const uint8_t *shstr_hdr = buf + shoff + (size_t)shstrndx * shentsize;
        const char *shstrtab     = (const char *)(buf + *(const uint64_t *)(shstr_hdr + 0x18));

        for (uint16_t i = 0; i < shnum; i++) {
            const uint8_t *sh = buf + shoff + (size_t)i * shentsize;
            uint32_t name_off = *(const uint32_t *)sh;
            if (strcmp(shstrtab + name_off, ".text") == 0) {
                *out_size = (size_t)(*(const uint64_t *)(sh + 0x20));
                return buf + *(const uint64_t *)(sh + 0x18);
            }
        }
    }
    // 2. Cas COFF (.obj Windows) : Machine x64 (0x8664) ou x86 (0x014C)
    else if (*(const uint16_t *)buf == 0x8664 || *(const uint16_t *)buf == 0x014C || *(const uint16_t *)buf == 0x5A4D) {
        uint16_t num_secs = *(const uint16_t *)(buf + 2);
        uint16_t opt_size = *(const uint16_t *)(buf + 16);
        const uint8_t *sec = buf + 20 + opt_size; // Chaque section fait 40 octets

        for (uint16_t i = 0; i < num_secs; i++, sec += 40) {
            if (strncmp((const char *)sec, ".text", 5) == 0) {
                *out_size = *(const uint32_t *)(sec + 16);
                return buf + *(const uint32_t *)(sec + 20);
            }
        }
    }

    return NULL;
}

static inline uint16_t read_u16_be(const uint8_t *p) {
    return (uint16_t)((*p << 8) | *(p + 1));
}

static inline uint16_t read_u16_le(const uint8_t *p) {
    return (uint16_t)(*p | (*(p + 1) << 8));
}

static inline uint32_t read_u32_le(const uint8_t *p) {
    return (uint32_t)(*p | (*(p + 1) << 8) | (*(p + 2) << 16) | (*(p + 3) << 24));
}

static inline uint32_t read_u32_be(const uint8_t *p) {
    return (uint32_t)((*p << 24) | (*(p + 1) << 16) | (*(p + 2) << 8) | *(p + 3));
}

static ArchType map_coff_machine(uint16_t machine, uint8_t *is_64) {
    switch (machine) {
        case 0x8664: *is_64 = 1; return ARCH_X86_64;
        case 0x014C: *is_64 = 0; return ARCH_X86;
        case 0xAA64: *is_64 = 1; return ARCH_ARM64;
        default:     return ARCH_UNKNOWN;
    }
}

BinaryInfo detect_binaryV2(const uint8_t *buf, size_t size) {
    BinaryInfo info = {0};
    if (!buf || size < 20) return info;
    printf("[DEBUG] size=%zu | first 8 bytes: %02X %02X %02X %02X %02X %02X %02X %02X\n",
       size, buf[0], buf[1], buf[2], buf[3], buf[4], buf[5], buf[6], buf[7]);

    uint32_t magic_be = read_u32_be(buf);
    uint32_t magic_le = read_u32_le(buf);

    // 1. ELF : 0x7F 'E' 'L' 'F'
    if (magic_be == 0x7F454C46) {
        info.format        = FMT_ELF;
        info.is_64bit      = (buf[4] == 2);
        info.is_big_endian = (buf[5] == 2);

        uint16_t e_machine = info.is_big_endian
                           ? read_u16_be(buf + 18)
                           : read_u16_le(buf + 18);

        switch (e_machine) {
            case 0x3E: info.arch = ARCH_X86_64; break;
            case 0x03: info.arch = ARCH_X86;    break;
            case 0x04: info.arch = ARCH_M68K;   break;
            case 0xB7: info.arch = ARCH_ARM64;  break;
            default:   info.arch = ARCH_UNKNOWN; break;
        }
        return info;
    }

    // 2. Amiga Hunk : HUNK_HEADER (0x03F3) ou HUNK_UNIT (0x03E7)
    if (magic_be == 0x000003F3 || magic_be == 0x000003E7) {
        info.format        = FMT_AMIGA_HUNK;
        info.arch          = ARCH_M68K;
        info.is_big_endian = 1;
        info.is_64bit      = 0;
        return info;
    }

    // 3. Mach-O (Little Endian)
    if (magic_le == 0xFEEDFACE || magic_le == 0xFEEDFACF) {
        info.format   = FMT_MACHO;
        info.is_64bit = (magic_le == 0xFEEDFACF);
        uint32_t cputype = read_u32_le(buf + 4);
        if (cputype == 0x01000007)      info.arch = ARCH_X86_64;
        else if (cputype == 0x0100000C) info.arch = ARCH_ARM64;
        return info;
    }

    // 3b. Mach-O Universal (Fat Binary) - toujours en Big Endian
    // Note : nfat_arch < 20 permet d'éviter la collision avec Java .class (0xCAFEBABE + version >= 45)
    if (magic_be == 0xCAFEBABE && read_u32_be(buf + 4) < 20 && size >= 28) {
        info.format = FMT_MACHO;
        uint32_t cputype = read_u32_be(buf + 8); // cputype de la 1ère slice
        if (cputype == 0x01000007)      { info.arch = ARCH_X86_64; info.is_64bit = 1; }
        else if (cputype == 0x0100000C) { info.arch = ARCH_ARM64;  info.is_64bit = 1; }
        return info;
    }

    // 4. PE Windows (.exe / .dll)
    if (read_u16_le(buf) == 0x5A4D && size >= 0x40) {
        uint32_t pe_off = read_u32_le(buf + 0x3C);
        if (pe_off <= size - 6 && read_u32_le(buf + pe_off) == 0x00004550) {
            info.format = FMT_PE;
            uint16_t machine = read_u16_le(buf + pe_off + 4);
            info.arch = map_coff_machine(machine, &info.is_64bit);
            return info;
        }
    }

    // 5. Formats rétro MOS 6502 (NES iNES "NES\x1A")
    if (magic_be == 0x4E45531A) {
        info.format = FMT_RAW;
        info.arch   = ARCH_6502;
        return info;
    }

    // 6. Intel HEX (.hex)
    if (buf[0] == ':' && isxdigit(buf[1])) {
        info.format = FMT_IHEX;
        info.arch   = ARCH_AVR;
        return info;
    }

    // 7. COFF brut (.obj Windows / MinGW)
    uint16_t coff_machine = read_u16_le(buf);
    uint16_t num_sections = read_u16_le(buf + 2);
    uint32_t sym_ptr      = read_u32_le(buf + 8);
    uint16_t opt_hdr_size = read_u16_le(buf + 16);
    ArchType coff_arch    = map_coff_machine(coff_machine, &info.is_64bit);

    if (coff_arch != ARCH_UNKNOWN &&
        num_sections > 0 && num_sections < 256 &&
        opt_hdr_size <= 256 &&
        sym_ptr < size) {
        info.format = FMT_COFF;
        info.arch   = coff_arch;
        return info;
    }

    // 8. Fallback binaire brut (ex: 6502 plat ou C64 .prg)
    info.format = FMT_RAW;
    info.arch   = ARCH_6502;
    return info;
}

BinaryInfo detect_binary(const uint8_t *buf, size_t size) {
    BinaryInfo info = {0};
    if (!buf || size < 20) return info;

    uint32_t magic_be = read_u32_be(buf);
    uint32_t magic_le = read_u32_le(buf);

    // 1. ELF : 0x7F 'E' 'L' 'F' (0x7F454C46 en Big Endian)
    if (magic_be == 0x7F454C46) {
        info.format        = FMT_ELF;
        info.is_64bit      = (*(buf + 4) == 2); // EI_CLASS: 1 = 32-bit, 2 = 64-bit
        info.is_big_endian = (*(buf + 5) == 2); // EI_DATA:  1 = LE, 2 = BE

        uint16_t e_machine = info.is_big_endian
                           ? (uint16_t)((*(buf + 18) << 8) | *(buf + 19))
                           : read_u16_le(buf + 18);

        if (e_machine == 0x3E)      info.arch = ARCH_X86_64;
        else if (e_machine == 0x03) info.arch = ARCH_X86;
        else if (e_machine == 0x04) info.arch = ARCH_M68K;
        else if (e_machine == 0xB7) info.arch = ARCH_ARM64;
        return info;
    }

    // 2. Amiga Hunk : HUNK_HEADER (0x000003F3) pour un exécutable ou HUNK_UNIT (0x000003E7) pour un .o Amiga
    if (magic_be == 0x000003F3 || magic_be == 0x000003E7) {
        info.format        = FMT_AMIGA_HUNK;
        info.arch          = ARCH_M68K;
        info.is_big_endian = 1;
        info.is_64bit      = 0;
        return info;
    }

    // 3. Mach-O (macOS) : 0xFEEDFACE (32-bit) / 0xFEEDFACF (64-bit) / 0xCAFEBABE (Universal Fat)
    if (magic_le == 0xFEEDFACE || magic_le == 0xFEEDFACF || magic_be == 0xCAFEBABE) {
        info.format   = FMT_MACHO;
        info.is_64bit = (magic_le == 0xFEEDFACF);
        uint32_t cputype = read_u32_le(buf + 4);
        if (cputype == 0x01000007)      info.arch = ARCH_X86_64;
        else if (cputype == 0x0100000C) info.arch = ARCH_ARM64;
        return info;
    }

    // 4. PE Windows (.exe / .dll) : commence par "MZ" (0x5A4D) + signature "PE\0\0" à e_lfanew
    if (read_u16_le(buf) == 0x5A4D && size >= 0x40) {
        uint32_t pe_off = read_u32_le(buf + 0x3C);
        if (pe_off + 6 <= size && read_u32_le(buf + pe_off) == 0x00004550) {
            info.format = FMT_PE;
            uint16_t machine = read_u16_le(buf + pe_off + 4);
            info.arch = map_coff_machine(machine, &info.is_64bit);
            return info;
        }
    }

    // 5. COFF brut (.obj Windows) : pas de Magic Number, on teste le champ Machine + NumberOfSections
    uint16_t coff_machine = read_u16_le(buf);
    uint16_t num_sections = read_u16_le(buf + 2);
    ArchType coff_arch    = map_coff_machine(coff_machine, &info.is_64bit);
    if (coff_arch != ARCH_UNKNOWN && num_sections > 0 && num_sections < 256) {
        info.format = FMT_COFF;
        info.arch   = coff_arch;
        return info;
    }

    // 6. Formats rétro MOS 6502 (NES iNES "NES\x1A" ou Commodore 64 .prg)
    if (magic_be == 0x4E45531A) { // "NES\x1A"
        info.format        = FMT_RAW;
        info.arch          = ARCH_6502;
        info.is_big_endian = 0;
        info.is_64bit      = 0;
        return info;
    }
    
    // 7. Intel HEX (.hex) : commence par ':' suivi d'un digit hexadécimal
    if (*buf == ':' && size >= 11 && isxdigit(*(buf + 1))) {
        info.format        = FMT_IHEX;
        info.arch          = ARCH_AVR; // Par défaut Arduino AVR (surchargeable via CLI)
        info.is_big_endian = 0;
        info.is_64bit      = 0;
        return info;
    }
    // Fallback binaire brut (ex: test_6502.bin généré par vasm -Fbin)
    info.format        = FMT_RAW;
    info.arch          = ARCH_6502; // Architecture par défaut pour un .bin plat (modifiable via CLI -arch)
    info.is_big_endian = 0;
    info.is_64bit      = 0;
    return info;

    return info;
}
/* =========================================================================
 * 5. MAIN DE TEST
 * ========================================================================= */



///////////////////////////////////////////////////////////////////////////////////////////////////////////////
///////////////////////////////////////////////////////////////////////////////////////////////////////////////
///////////////////////////////////////////////////////////////////////////////////////////////////////////////
///////////////////////////////////////////////////////////////////////////////////////////////////////////////
///////////////////////////////////////////////////////////////////////////////////////////////////////////////
/// @brief LECTURE HEAD











static uint8_t hex_byte(const char *p) {
    uint8_t hi = (uint8_t)((*p >= 'a') ? (*p - 'a' + 10) : (*p >= 'A') ? (*p - 'A' + 10) : (*p - '0'));
    uint8_t lo = (uint8_t)((*(p + 1) >= 'a') ? (*(p + 1) - 'a' + 10) : (*(p + 1) >= 'A') ? (*(p + 1) - 'A' + 10) : (*(p + 1) - '0'));
    return (uint8_t)((hi << 4) | lo);
}

bool parse_ihex(const uint8_t *txt, size_t txt_size, uint8_t **out_bin, size_t *out_size) {
    // 64 Ko couvrent largement la Flash d'un Arduino Uno (ATmega328P = 32 Ko)
    size_t cap = 0x10000;
    uint8_t *mem = calloc(1, cap);
    if (!mem) return false;

    uint32_t base_addr = 0;
    size_t   max_addr  = 0;
    size_t   pos       = 0;

    while (pos < txt_size) {
        // Avancer jusqu'au ':' de début de ligne
        while (pos < txt_size && *(txt + pos) != ':') pos++;
        if (pos + 11 > txt_size) break;
        pos++; // Saute ':'

        const char *line = (const char *)(txt + pos);
        uint8_t  len  = hex_byte(line);
        uint16_t addr = (uint16_t)((hex_byte(line + 2) << 8) | hex_byte(line + 4));
        uint8_t  type = hex_byte(line + 6);

        if (pos + 8 + (size_t)len * 2 + 2 > txt_size) break;

        if (type == 0x00) {
            // Enregistrement de données (Data)
            uint32_t full_addr = base_addr + addr;
            for (uint8_t i = 0; i < len; i++) {
                if (full_addr + i < cap) {
                    *(mem + full_addr + i) = hex_byte(line + 8 + (size_t)i * 2);
                }
            }
            if (full_addr + len > max_addr) max_addr = full_addr + len;
        } else if (type == 0x01) {
            // Fin de fichier (EOF)
            break;
        } else if (type == 0x02) {
            // Extended Segment Address (x16)
            uint16_t seg = (uint16_t)((hex_byte(line + 8) << 8) | hex_byte(line + 10));
            base_addr = (uint32_t)seg << 4;
        } else if (type == 0x04) {
            // Extended Linear Address (bits hauts 16..31, pour Arduino Mega 2560)
            uint16_t hi = (uint16_t)((hex_byte(line + 8) << 8) | hex_byte(line + 10));
            base_addr = (uint32_t)hi << 16;
        }

        pos += 8 + (size_t)len * 2 + 2;
    }

    *out_bin  = mem;
    *out_size = max_addr;
    return (max_addr > 0);
}

///////////////////////////////////////////////////////////////////////////////////////////////////////////////
///////////////////////////////////////////////////////////////////////////////////////////////////////////////
///////////////////////////////////////////////////////////////////////////////////////////////////////////////
///////////////////////////////////////////////////////////////////////////////////////////////////////////////
///////////////////////////////////////////////////////////////////////////////////////////////////////////////
/// @brief LECTURE HEAD

void Head_Init(const uint8_t *code, size_t max_len, uint64_t start_addr,
               LECTURE_HEAD *head, const INSTRUCTION_DEF *lexicon) {
    memset(head, 0, sizeof(LECTURE_HEAD));

    head->to_read = max_len;
    head->next    = code;
    head->addr    = start_addr;
    head->lexicon = lexicon;

    if (lexicon == LEXICON_M68K) {
       
        head->ali.ptr_size = 4;
        head->ali.sp_reg = REG_A7;
        head->ali.reg_base = REG_D0;
        head->big_endian   = true;
        head->reading_mode = 2;
        head->lex_size     = LEXICON_M68K_COUNT;
    } else if (lexicon == LEXICON_X86_64) {
     
        head->ali.ptr_size = 8;
        head->ali.sp_reg = REG_RSP;
        head->ali.reg_base = REG_RAX;
        head->big_endian   = false;
        head->reading_mode = 1;
        head->lex_size     = LEXICON_X86_64_COUNT;
    } else if (lexicon == LEXICON_6502) {     
        head->ali.ptr_size = 2;
        head->ali.sp_reg   = REG_NONE;
        head->ali.reg_base = REG_6502_X;
        head->big_endian   = false;
        head->reading_mode = 1;
        head->lex_size     = LEXICON_6502_COUNT;
    
    }else if (lexicon == LEXICON_AVR) {
        head->ali.ptr_size = 2;
        head->ali.sp_reg   = REG_AVR_SP; // Ou REG_NONE si pile gérée à part
        head->ali.reg_base = REG_AVR_R0; // r0..r31 recalés à 0 dans vm.regs[]
        head->big_endian   = false;      // Little Endian (mots 16 bits)
        head->reading_mode = 2;          // Lecture par mots de 16 bits
        head->lex_size     = LEXICON_AVR_COUNT;
    }
    // Prêt pour Arduino AVR :
    // else if (lexicon == LEXICON_AVR) { head->big_endian = false; head->reading_mode = 2; ... }
}

static uint64_t find_next_symbol_addr(const LECTURE_HEAD *head, uint64_t current_addr) {
    uint64_t nearest = UINT64_MAX;
    if (!head || !head->symbols) return nearest;

    for (size_t i = 0; i < head->symbols->count; i++) {
        const SYMBOL *s = head->symbols->data + i;
        if (s->section_idx == head->section_id && s->address > current_addr && s->address < nearest) {
            nearest = s->address;
        }
    }
    return nearest;
}

void decode_next(LECTURE_HEAD *head, InstructionVec *vec) {
    if (!head || head->to_read == 0) return;

    const uint8_t *start_next = head->next;
    size_t start_to_read      = head->to_read;
    uint64_t start_addr       = head->addr;
    uint8_t  rex        = 0;
    uint32_t op_word    = 0;

    // 1. Lecture de l'en-tête d'opcode selon le mode de l'architecture
    if (head->reading_mode == 1) {
        // Mode flux d'octets (x86 / x86_64)
        uint8_t b = head_read8(head);
        if (head->lexicon == LEXICON_X86_64)
            if (b >= 0x40 && b <= 0x4F) {
            rex = b;
            if (head->to_read == 0) return;
            b = head_read8(head);
        }
        op_word = b;
        // Si préfixe 2 octets (0x0F), on lit le 2e octet d'opcode
        if (b == 0x0F && head->to_read > 0) {
            op_word = (0x0F00 | head_read8(head));
        }
    } else {
        // Mode mots 16 bits (Motorola 68000, Arduino AVR)
        if (head->to_read < 2) { head_read8(head); return; }
        op_word = head_read16(head);
    }

    bool is_64bit = (rex & 0x08) != 0;

    // 2. Recherche dans le lexique attaché à la tête de lecture
    const INSTRUCTION_DEF *matched = NULL;
    size_t matched_idx = DEF_UNKNOWN;

    for (size_t i = 0; i < head->lex_size; i++) {
        const INSTRUCTION_DEF *def = head->lexicon + i;
        if ((op_word & def->mask) == def->pattern) {
            // Vérification du sous-opcode ModR/M si exigé (x86 groupes 0x83, 0xC7, 0xFF)
            if (def->modrm_ext >= 0) {
                if (head->to_read == 0) continue;
                uint8_t modrm_reg = (*head->next >> 3) & 0x07;
                if (modrm_reg != (uint8_t)def->modrm_ext) continue;
            }
            matched = def;
            matched_idx = i;
            break;
        }
    }

    INSTRUCTION ins = { .address = start_addr, .def_idx = (uint16_t)matched_idx };

    // Fallback si inconnu dans le lexique
    if (!matched) {
        ins.opcode = OP_DB;
        ins.ops[OP_DST] = (OPERAND){ .type = OPER_IMM, .val = op_word};
        ins.size = (uint8_t)(head->addr - start_addr);
        vec_push(vec, ins);
        return;
    }

    ins.opcode = matched->opcode;

    // 3. Décodage ModR/M préalable si x86 et qu'un opérande en a besoin
    OPERAND modrm_reg_op = {0}, modrm_rm_op = {0};
    if (head->reading_mode == 1) {
        bool needs_modrm = false;
        for (int k = 0; k < MAX_OPERANDS; k++) {
            uint8_t enc = *(matched->op_encodings + k);
            if (enc == ENC_MODRM_REG || enc == ENC_MODRM_RM) needs_modrm = true;
        }
        if (needs_modrm && head->to_read > 0) {
            size_t used = decode_modrm(head->next, rex, is_64bit, &modrm_reg_op, &modrm_rm_op);
            head->next    += used;
            head->to_read -= used;
            head->addr    += used;
        }
    }

    // Largeur d'opérande (utile pour les immédiats #imm du 68000)
    uint8_t width = 4;
    if (strstr(matched->name, ".b")) width = 1;
    else if (strstr(matched->name, ".w")) width = 2;

    DECODE_CTX ctx = {
        .head       = head,
        .op_word    = op_word,
        .start_addr = start_addr,
        .rex        = rex,
        .width      = width,
        .modrm_reg  = modrm_reg_op,
        .modrm_rm   = modrm_rm_op
    };
    
    // 4. Interprétation des paramètres selon op_encodings
    for (int k = 0; k < MAX_OPERANDS; k++) {
        uint8_t enc = *(matched->op_encodings + k);
        if (enc == ENC_NONE) break;
        if (PARAM_DECODERS[enc]) {
            PARAM_DECODERS[enc](&ctx, ins.ops + k);
        }
    }

    // Vérifie si l'instruction décodée a franchi l'adresse d'un symbole connu (ex: début d'une fonction après des données)
    uint64_t next_sym = find_next_symbol_addr(head,start_addr); // Retourne l'adresse du 1er symbole > start_addr (ou UINT64_MAX)
    if (head->addr > next_sym && (next_sym - start_addr) >= 2) {
        // On rembobine la tête et on émet un mot brut (OP_DB) de 2 octets pour ne pas désynchroniser le label suivant !
        head->next    = start_next;
        head->to_read = start_to_read;
        head->addr    = start_addr;

        uint16_t raw_word = head_read16(head);
        ins = (INSTRUCTION){
            .address = start_addr,
            .def_idx = DEF_UNKNOWN,
            .opcode  = OP_DB,
            .size    = 2
        };
        ins.ops[OP_DST] = (OPERAND){ .type = OPER_IMM, .val = raw_word};
    }

    ins.size = (uint8_t)(head->addr - start_addr);

    // Normalisation canonique : ops[0] = Destination, ops[1] = Source
    if (head->lexicon == LEXICON_M68K && (ins.ops + 1)->type != OPER_NONE) {
    OPERAND tmp = *(ins.ops + 0);
    *(ins.ops + 0) = *(ins.ops + 1);
    *(ins.ops + 1) = tmp;
    }
    vec_push(vec, ins);
}

/* =========================================================================
 * VIRTUAL MACHINE DEBUGGER
 * ========================================================================= */

void print_hex_ascii_dump(const uint8_t *sec_bytes, size_t sec_size, const char *sec_name) {
    if (!sec_bytes || sec_size == 0) return;

    printf("\n; =============== DATA SECTION: %s (%zu octets) ===============\n", sec_name, sec_size);

    for (size_t offset = 0; offset < sec_size; offset += 16) {
        // 1. Adresse relative dans la section
        printf("  0x%04zx:  ", offset);

        // 2. Colonne Hexa (16 octets par ligne, avec un espace supplémentaire au milieu)
        for (size_t b = 0; b < 16; b++) {
            if (b == 8) printf(" ");
            if (offset + b < sec_size) {
                printf("%02X ", *(sec_bytes + offset + b));
            } else {
                printf("   ");
            }
        }

        // 3. Colonne ASCII à droite
        printf(" |");
        for (size_t b = 0; b < 16 && (offset + b) < sec_size; b++) {
            uint8_t ch = *(sec_bytes + offset + b);
            printf("%c", (ch >= 32 && ch <= 126) ? (char)ch : '.');
        }
        printf("|\n");
    }
}

static void dbg_print_regs(const VIRTUAL_MACHINE *vm, ARCH_LIFT_INFO arch) {
    printf("  PC = 0x%04llx | Flags: Z=%llu N=%llu C=%llu V=%llu\n",
           (unsigned long long)vm->pc,
           (unsigned long long)vm_read(vm, var_reg(1, REG_FLAG_Z)),
           (unsigned long long)vm_read(vm, var_reg(1, REG_FLAG_N)),
           (unsigned long long)vm_read(vm, var_reg(1, REG_FLAG_C)),
           (unsigned long long)vm_read(vm, var_reg(1, REG_FLAG_V)));

    if (arch.reg_base == REG_D0) {
        // Motorola 68000 (D0..D7, A0..A7)
        for (int i = 0; i < 8; i++)
            printf("  d%d = 0x%08llx%s", i, (unsigned long long)vm_read(vm, var_reg(4, REG_D0 + i)), (i == 3 || i == 7) ? "\n" : "");
        for (int i = 0; i < 8; i++)
            printf("  a%d = 0x%08llx%s", i, (unsigned long long)vm_read(vm, var_reg(4, REG_A0 + i)), (i == 3 || i == 7) ? "\n" : "");
    } else if (arch.reg_base == REG_6502_X) {
        // MOS 6502 (A, X, Y)
        printf("  A = 0x%02llx  X = 0x%02llx  Y = 0x%02llx\n",
               (unsigned long long)vm_read(vm, var_reg(1, REG_6502_A)),
               (unsigned long long)vm_read(vm, var_reg(1, REG_6502_X)),
               (unsigned long long)vm_read(vm, var_reg(1, REG_6502_Y)));
    } else {
        // x86_64 (RAX..R15)
        for (int i = 0; i < 16; i++)
            printf("  %-3s = 0x%016llx%s", REG_NAMES[REG_RAX + i],
                   (unsigned long long)vm_read(vm, var_reg(8, REG_RAX + i)), (i % 4 == 3) ? "\n" : "");
    }
}

static void dbg_dump_mem(const VIRTUAL_MACHINE *vm, uint64_t addr, size_t len) {
    for (size_t off = 0; off < len && (addr + off) < vm->ram_size; off += 16) {
        printf("  0x%04llx: ", (unsigned long long)(addr + off));
        for (size_t j = 0; j < 16 && (addr + off + j) < vm->ram_size; j++)
            printf("%02X ", vm->ram[addr + off + j]);
        printf("\n");
    }
}

void vm_debug(VIRTUAL_MACHINE *vm, LECTURE_HEAD base_head) {
    
    
    InstructionVec ivec = {0};
    Instructions ir = {0};
    uint64_t bp = UINT64_MAX; // Point d'arrêt courant (UINT64_MAX = aucun)
    bool running = false;     // true quand on tape 'c' (continue)

    printf("\n=== SEPA DEBUGGER (s:step | r:regs | m <addr>:mem | b <addr>:break | c:cont | q:quit) ===\n");

    while (vm->pc < vm->ram_size) {
        // 1. Décoder l'instruction à vm->pc
        LECTURE_HEAD step_head = base_head;
        step_head.next    = vm->ram + vm->pc;
        step_head.to_read = vm->ram_size - vm->pc;
        step_head.addr    = vm->pc;

        ivec.count = 0;
        decode_next(&step_head, &ivec);
        if (ivec.count == 0) break;

        const INSTRUCTION *ins = &ivec.data[0];
        if (ins->opcode == UOP_TRAP || ins->opcode == UOP_DB) {
            printf("[DBG] Arret sur TRAP/DB a 0x%04llx\n", (unsigned long long)vm->pc);
            break;
        }

        // Arrêt si on atteint le breakpoint
        if (running && vm->pc == bp) {
            printf("[DBG] Breakpoint atteint a 0x%04llx !\n", (unsigned long long)vm->pc);
            running = false;
        }

        ir.count = 0;
        lift_instruction(ins, step_head.lexicon, step_head.ali, &ir);

        // 2. En mode pas à pas, afficher l'instruction et attendre une commande
        if (!running) {
            const char *mnem = (ins->def_idx != DEF_UNKNOWN) ? step_head.lexicon[ins->def_idx].name : "db";
            printf("\n-> 0x%04llx: %-6s\n", (unsigned long long)vm->pc, mnem);
            print_ir(&ir, step_head.ali);

            while (1) {
                printf("(sepa-dbg)> ");
                fflush(stdout);

                char line[64];
                if (!fgets(line, sizeof(line), stdin)) { vm->pc = UINT64_MAX; break; }

                if (line[0] == '\n' || line[0] == 's') {
                    break; // Exécute 1 instruction
                } else if (line[0] == 'c') {
                    running = true;
                    break; // Continue jusqu'au breakpoint ou la fin
                } else if (line[0] == 'r') {
                    dbg_print_regs(vm, step_head.ali);
                } else if (line[0] == 'm') {
                    uint64_t addr = 0;
                    if (sscanf(line + 1, "%llx", &addr) == 1) dbg_dump_mem(vm, addr, 64);
                    else printf("  Usage: m <adresse_hex> (ex: m 200)\n");
                } else if (line[0] == 'b') {
                    if (sscanf(line + 1, "%llx", &bp) == 1)
                        printf("  Breakpoint pose a 0x%04llx\n", (unsigned long long)bp);
                    else printf("  Usage: b <adresse_hex> (ex: b 10)\n");
                } else if (line[0] == 'q') {
                    vm->pc = UINT64_MAX;
                    break;
                }
            }
            if (vm->pc >= vm->ram_size) break;
        }

        // 3. Exécuter l'instruction courante
        vm_exec_ir(vm, &ir, ins->size);
    }

    printf("\n=== FIN EXECUTION (PC = 0x%llx) ===\n", (unsigned long long)vm->pc);
    dbg_print_regs(vm, base_head.ali);

    vec_free(&ir);
    vec_free(&ivec);
}

/* =========================================================================
 * VIRTUAL MACHINE RUN
 * ========================================================================= */

void vm_run(VIRTUAL_MACHINE *vm, const INSTRUCTION_DEF *lexicon, size_t max_steps) {
    InstructionVec ivec = {0};
    Instructions ir = {0};

    for (size_t step = 0; step < max_steps && vm->pc < vm->ram_size; step++) {
        LECTURE_HEAD head;
        Head_Init(vm->ram + vm->pc, vm->ram_size - vm->pc, vm->pc, &head, lexicon);
        ivec.count = 0;
        decode_next(&head, &ivec);
        if (ivec.count == 0) break;

        const INSTRUCTION *ins = &ivec.data[0];
        if (ins->opcode == UOP_TRAP || ins->opcode == UOP_DB) {
            vm->pc = UINT64_MAX;
            break;
        }

        ir.count = 0;
        lift_instruction(ins, lexicon, head.ali, &ir);
        uint64_t real_pc = vm->pc;
        vm_exec_ir(vm, &ir, ins->size);
        printf("[VM] Clock : 0x%04llx -> 0x%04llx (%s)\n", 
               (unsigned long long)step, 
               (unsigned long long)real_pc, 
               lexicon[ins->def_idx].name);
    }

    vec_free(&ir);
    vec_free(&ivec);
}

void run_emulator(const LECTURE_HEAD head,uint8_t *buf, size_t total, bool debug)
{
    // --- TEST D'EXÉCUTION DANS LA VIRTUAL MACHINE ---
    VIRTUAL_MACHINE vm = {
        .ram        = calloc(1, 0x10000), // 64 Ko de RAM virtuelle
        .ram_size   = 0x10000,
        .pc         = 0x0000,
        .big_endian = (head.lexicon == LEXICON_M68K)
    };
    memcpy(vm.ram, buf, total);

    if (head.lexicon == LEXICON_X86_64) {
        // Appel de boucle_somme(5) à l'adresse 0x000a avec adresse de retour sentinelle sur RSP
        vm_write(&vm, var_reg(8, REG_RSP), 0x8000);
        vm_write(&vm, (VARIABLE){ SPACE_RAM, 8, 0x8000 }, UINT64_MAX);
        vm_write(&vm, var_reg(4, REG_ECX), 5);
        vm.pc = 0x000a;

        if(debug)
            vm_debug(&vm, head);
        else
            vm_run(&vm, head.lexicon, 500);
        printf("\n[VM x86_64] boucle_somme(5) -> EAX = %llu (attendu: 15)\n",
               (unsigned long long)vm_read(&vm, var_reg(4, REG_EAX)));
    }
    else if (head.lexicon == LEXICON_6502) {
        vm.ram[0x0018] = 0x00; // BRK juste après top $1234 pour stopper la VM proprement
        vm.pc = 0x0000;

        
        vm_run(&vm, head.lexicon, 500);
        printf("\n[VM 6502] Fin execution -> A = 0x%02llX, X = 0x%02llX | RAM[$0200..$0203] = %02X %02X %02X %02X | RAM[$20] = 0x%02X\n",
               (unsigned long long)vm_read(&vm, var_reg(1, REG_6502_A)),
               (unsigned long long)vm_read(&vm, var_reg(1, REG_6502_X)),
               vm.ram[0x0200], vm.ram[0x0201], vm.ram[0x0202], vm.ram[0x0203],
               vm.ram[0x0020]);
    }else if (head.lexicon == LEXICON_M68K) {
        // Initialiser la pile SP (A7) en haut de la RAM avec l'adresse de retour sentinelle
        vm_write(&vm, var_reg(4, REG_A7), 0x8000);
        vm_write(&vm, (VARIABLE){ SPACE_RAM, 4, 0x8000 }, 0xFFFFFFFF);
        vm.pc = 0x0000;

        
        vm_run(&vm, head.lexicon, 10000);
        printf("\n[VM 68000] Fin execution -> D0 = 0x%08llX, D1 = 0x%08llX, D2 = 0x%08llX, A0 = 0x%08llX\n",
               (unsigned long long)vm_read(&vm, var_reg(4, REG_D0)),
               (unsigned long long)vm_read(&vm, var_reg(4, REG_D1)),
               (unsigned long long)vm_read(&vm, var_reg(4, REG_D2)),
               (unsigned long long)vm_read(&vm, var_reg(4, REG_A0)));
    }else if (head.lexicon == LEXICON_AVR) {
        vm.pc = 0x0000;
        vm_run(&vm, head.lexicon, 25); // Fait tourner 2 clignotements complets !
        uint8_t portb = vm.ram[0x25];
        printf("\n[VM AVR] DDRB = 0x%02X | PORTB = 0x%02X -> LED Broche 13 : %s\n",
               vm.ram[0x24], portb, (portb & 0x20) ? "[ALLUMEE]" : "[ETEINTE]");
    }

    free(vm.ram);
}

const char *fmt_name(FileFormat f) {
    switch (f) {
        case FMT_ELF:        return "ELF (.o / ELF binary)";
        case FMT_PE:         return "PE (.exe / .dll)";
        case FMT_COFF:       return "COFF (.obj)";
        case FMT_AMIGA_HUNK: return "Amiga Hunk (68000)";
        case FMT_MACHO:      return "Mach-O (macOS)";
        case FMT_IHEX:        return "I-HEX (AVR)";
        default:             return "Inconnu";
    }
}

const char *arch_name(ArchType a) {
    switch (a) {
        case ARCH_X86:    return "x86 (32-bit)";
        case ARCH_X86_64: return "x86_64 (64-bit)";
        case ARCH_M68K:   return "Motorola 68000";
        case ARCH_ARM64:  return "ARM64 (AArch64)";
        case ARCH_6502:   return "MOS 6502";
        case ARCH_AVR:    return "AVR";
        default:          return "Inconnue";
    }
}

#include "mg_ram.h"
#include "mp_thread.h"

mg_tv_vram g_tv_vram;
extern bool volatile g_system_running;

void mg_test_vulkan(void);
void mg_ex_main(void)
{

    FILE *f = fopen("system.bin", "rb");
    if (!f){ printf("!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!MAUVAIS NOM!!!!!!!!!!!!!!!!!!!!!!!!"); return;
                    }

    fseek(f, 0, SEEK_END);
    size_t fsize = ftell(f);
    rewind(f);

    uint8_t *buf = malloc(fsize);
    fread(buf, 1, fsize, f);
    fclose(f);

    size_t total = 0;
    const uint8_t *code = find_text_section(buf, &total);

    uint8_t sample_code[] = {
    0x55,
    0x48, 0x89, 0xE5,
    0x89, 0x7D, 0xFC,
    0x89, 0x75, 0xF8,
    0x8B, 0x55, 0xFC,
    0x8B, 0x45, 0xF8,
    0x01, 0xD0,
    0x5D,
    0xC3
    };

    // 0. Détection du code
    BinaryInfo info = detect_binaryV2(buf, fsize);
    printf("[*] Format : %s | CPU : %s | %s\n",
       fmt_name(info.format), arch_name(info.arch),
       info.is_big_endian ? "Big Endian" : "Little Endian");

    // 1. Sélection du lexique selon l'architecture détectée au début
    const INSTRUCTION_DEF *lex = (info.arch == ARCH_M68K) ? LEXICON_M68K : LEXICON_X86_64;
    if(info.arch == ARCH_6502)lex = LEXICON_6502;
    
    uint8_t *ihex_bin = NULL;
    size_t   ihex_size = 0;
    if (info.format == FMT_IHEX && parse_ihex(buf, fsize, &ihex_bin, &ihex_size)) {
        // On remplace le buffer texte ASCII par le binaire décodé !
        free(buf);
        buf   = ihex_bin;
        fsize = ihex_size;
    }
    if(info.arch == ARCH_AVR)lex = LEXICON_AVR;

    // 2. Création des vecteurs
    InstructionVec vec = {0};
    SectionVec sections = {0};
    SymbolVec symbols = {0};
    RelocVec table_de_rellocation = {0};
    
    // 3. Détections des sections et des symboles
    parse_sections(buf, fsize, &sections,&symbols,&table_de_rellocation);
    parse_symbols(buf, &symbols);
   

    for(int i=0;i<symbols.count;i++)
    {
       printf("0x%04llx: %s\n",symbols.data[i].address,symbols.data[i].symbol_name);
    }
        
    for (uint16_t i = 0; i < sections.count; i++)
    {
        printf("%zu : %s\n", sections.data[i].position, sections.data[i].section_name);
        if (!strncmp(sections.data[i].section_name, ".text", 5))
        {
            sections.data[i].depart = vec.count;
            code = buf + sections.data[i].position;
            total = sections.data[i].size;

            LECTURE_HEAD head;
            Head_Init(code, total, 0, &head, lex);
            head.section_id = i;
            head.symbols = &symbols;
            
            
            while (head.to_read > 0) {
                decode_next(&head, &vec);
            }
            // Affichage immédiat de cette section avec ses fonctions et labels
            print_section_disasmV2(&head,code, &sections.data[i], (uint16_t)i,&table_de_rellocation, &vec, &symbols, lex);
            run_emulator(head,buf + sections.data[i].position,sections.data[i].size,false);
           
        
        
        }else if (sections.data[i].size > 0 && sections.data[i].position > 0) {
        // Dump Hexa + ASCII pour .data, .rdata, .idata...
        print_hex_ascii_dump(buf + sections.data[i].position,
                             sections.data[i].size,
                             sections.data[i].section_name);
    }
    }
    //print_ir_vector(code, &vec);

    
    
    
    
    
    free(buf);
    vec_free(&table_de_rellocation);
    vec_free(&symbols);
    vec_free(&sections);
    vec_free(&vec);
     
    // Passe 1 : Remplissage du vecteur d'instructions numériques
   
/*    total = sizeof(sample_code);
    while (offset < total) {
        offset += disasm_one(sample_code + offset, total - offset, offset, &vec);
    }

    // Passe 2 : Boucle d'affichage
    print_ir_vector(sample_code, &vec);*/

    printf("MIRE START");
    uint8_t frame = 0;
    while (g_system_running) {
    for (int y = 0; y < TV_HEIGHT; y++) {
        for (int x = 0; x < TV_WIDTH; x++) {
            uint8_t r = (uint8_t)(x + frame);
            uint8_t g = (uint8_t)(y + frame * 2);
            uint8_t b = (uint8_t)((x ^ y) + frame);
            g_tv_vram.pixels[y * TV_WIDTH + x] = (0xFF << 24) | (b << 16) | (g << 8) | r;
        }
    }
    g_tv_vram.dirty = true;
    frame++;
    mp_sleep_ms(16);
    }
    printf("MIRE END");

}


// Petite fonction utilitaire pour comparer sans tenir compte de la casse
int egal_insensible(const char *s1, const char *s2) {
    while (*s1 && *s2) {
        if (tolower((unsigned char)*s1) != tolower((unsigned char)*s2)) {
            return 0;
        }
        s1++;
        s2++;
    }
    return *s1 == *s2;
}

int decode(int argc, char *arv[]) {
    // 1. Sécurité : vérifier qu'un argument a bien été fourni
    if (argc < 2) {
        printf("Aucun argument fourni. Tapes 'help' pour l'aide.\n");
        return 1;
    }

    // 2. Comparaison insensible à la casse (évite aussi un test inutile avec else if)
    if (egal_insensible(arv[1], "test")) {
        mg_test_vulkan();
    } else if (egal_insensible(arv[1], "help")) {
        printf("Tapes test pour lancer\n");
    } else {
        printf("Commande inconnue : %s\n", arv[1]);
        return 1;
    }

    return 0;
}



typedef union
{
    float c[4];
    struct {float x,y,z,w;};
}vec4;

VEC_DEF(char,chiffres);

typedef struct nombre
{
    bool negatif;
    uint32_t unite;
    chiffres chiffres;
}nombre;

int nombre_valeur(nombre* p_n,int32_t pos)
{
    if(!p_n)return 0;
    if(!p_n->chiffres.capacity)return 0;
    if(pos > (int32_t)p_n->unite)return 0;
    uint32_t p = p_n->unite - pos;
    if(p >= p_n->chiffres.count) return 0;
    return p_n->chiffres.data[p] - 48;
}

int nombre_valeur_absolue(nombre* p_n,int32_t pos)
{
    if(!p_n)return 0;
    if(!p_n->chiffres.capacity)return 0;
    if(pos > (int32_t)p_n->unite)return 0;
    uint32_t p = p_n->unite - pos;
    if(p > p_n->unite) return 0;
    return p_n->chiffres.data[p] - 48;
}

bool nombre_resize(nombre* p_n,int32_t entiere,int32_t decimale)
{
   uint32_t total = entiere + decimale + 1;
   p_n->unite = entiere;
   if(p_n->chiffres.capacity > total)return true;
   vec_reserve(&p_n->chiffres,total);
   if(p_n->chiffres.data)return true;
   return false;
}

int32_t nombre_decimale(nombre* p_n)
{
    uint32_t entiere = p_n->unite + 1;
    return p_n->chiffres.count - entiere;
}

int nombre_double(nombre* p_n)
{
    int32_t entiere = p_n->unite + 1;
    int32_t v = 0;
    for(int32_t i= -nombre_decimale(p_n); i < entiere; i++)
    {
        v += nombre_valeur(p_n,i) * 2;
        if(v > 9)
        {
            p_n->chiffres.data[p_n->unite - i] = (v - 10) + 48;
            v = 1;continue; 
        }
        p_n->chiffres.data[p_n->unite - i] = v + 48;
        v = 0;
    }
    if(v)    
    {
        vec_front_add(&p_n->chiffres,1);
        p_n->unite++;
        p_n->chiffres.data[0] = '1';
    }
}

bool nombre_egal(nombre* p_a, nombre* p_n)
{
    if(p_a->chiffres.capacity < p_n->chiffres.capacity)
    {
        vec_reserve(&p_a->chiffres,p_n->chiffres.capacity);
    }
    if(!p_a->chiffres.data)return false;
    memcpy(p_a->chiffres.data,p_n->chiffres.data,p_n->chiffres.count);
    p_a->chiffres.count = p_n->chiffres.count;
    p_a->unite = p_n->unite;
    p_a->negatif = p_n->negatif;
    return true;
}

bool nombre_ajoute(nombre* p_a, nombre* p_n)
{
    nombre result = {0};
    nombre* dest = p_a;
    if(p_a->chiffres.capacity < p_n->chiffres.capacity)
    {
        nombre* swap = p_n;
        p_n = p_a;
        p_a = swap;
    }
    nombre_egal(&result,p_a);
    int32_t entiere = p_a->unite + 1;
    int32_t v = 0;
    for(int32_t i= -nombre_decimale(p_a); i < entiere; i++)
    {
        v += nombre_valeur(p_a,i) + nombre_valeur(p_n,i);
        if(v > 9)
        {
            result.chiffres.data[p_a->unite - i] = (v - 10) + 48;
            v = 1;continue; 
        }
        result.chiffres.data[p_a->unite - i] = v + 48;
        v = 0;
    }
    if(v)    
    {
        vec_front_add(&result.chiffres,1);
        result.unite++;
        result.chiffres.data[0] = '1';
    }
    nombre_egal(dest,&result);
}

bool nombre_plusgrand(nombre* p_a, nombre* p_n)
{
    if(p_a->unite > p_a->unite)return true;

    for(int32_t i=0; i < p_a->chiffres.count; i++)
    {
        if(i < p_n->chiffres.count)
            if(p_a->chiffres.data[i] > p_n->chiffres.data[i])return true;
    }
    return false;
}

bool nombre_enleve(nombre* p_a, nombre* p_n)
{
    nombre result = {0};
    nombre* r = p_a;
    if(!nombre_plusgrand(p_a,p_n))
    {
        nombre* swap = p_n;
        p_n = p_a;
        p_a = swap;
        result.negatif = true;
    }
    int32_t entiere0 = p_a->unite;
    if(p_n->unite > entiere0)entiere0 = p_n->unite;
    int32_t decimale1 = nombre_decimale(p_a);
    int32_t decimale2 = nombre_decimale(p_n);
    if(decimale1 > decimale2)
        {
        nombre_resize(&result,entiere0,decimale1);
        }
    else{
        nombre_resize(&result,entiere0,decimale2);
        decimale1 = decimale2;
        }
    int32_t entiere = result.unite + 1;
    int32_t v = 0;
    for(int32_t i= -decimale1; i < entiere; i++)
    {
        v += nombre_valeur(p_a,i) - nombre_valeur(p_n,i);
        if(v < 0)
        {
            result.chiffres.data[result.unite - i] = (v + 10) + 48;
            v = -1;continue; 
        }
        result.chiffres.data[result.unite - i] = v + 48;
        v = 0;
    }
    if(v)    
    {
        vec_front_add(&result.chiffres,1);
        result.unite++;
        result.chiffres.data[0] = '-';
    }
    nombre_egal(r,&result);
}



void nombre_printf(nombre* p_n)
{
    int32_t i= 0;
    if(p_n->negatif)printf("-");
    for(; i <= p_n->unite; i++)
        printf("%c", p_n->chiffres.data[i]);
    printf(".");
    for(; i < p_n->chiffres.count; i++)
        printf("%c", p_n->chiffres.data[i]);
}

int test_audio();

int main(int argc, char *arv[]) {

    test_audio();
    /*    VEC_DEF(int,pipo2);

    pipo2 lapile = { 0 };
    int voyons;
    vec4 vecteur = {0};
    vecteur.y = 2.0f;

    nombre a = {0};
    vec_push(&a.chiffres,'0');
    vec_push(&a.chiffres,'0');
    vec_push(&a.chiffres,'1');
    vec_push(&a.chiffres,'0');
    vec_push(&a.chiffres,'0');
    a.unite = 2;
    int x = nombre_valeur(&a,0);
    x = nombre_valeur_absolue(&a,1);
    x = nombre_valeur_absolue(&a,2);
    x = nombre_valeur_absolue(&a,3);
    x = nombre_valeur_absolue(&a,-1);
    x = nombre_valeur_absolue(&a,-3);
    x = nombre_decimale(&a);
    nombre_printf(&a);
    nombre_double(&a);
    printf("\r");
    nombre_printf(&a);
    nombre_double(&a);
    printf("\r");
    nombre_printf(&a);
    nombre_double(&a);
    printf("\r");
    nombre_printf(&a);
    
    
    for(int i;i<10;i++)
    {
        nombre_double(&a);
        printf("\r");
        nombre_printf(&a);
    }

    nombre b = {0};
    nombre_egal(&b,&a);

     for(int i;i<10;i++)
    {
        nombre_double(&b);
        printf("\r");
        nombre_printf(&b);
    }
    printf("\r\n A: ");
    nombre_printf(&a);
    printf("\r\n B: ");
    nombre_printf(&b);
    nombre_ajoute(&a,&b);
    printf("\r\n R: ");
    nombre_printf(&a);
    nombre_enleve(&a,&b);
    printf("\r\n R: ");
    nombre_printf(&a);
    nombre_enleve(&a,&a);
    printf("\r\n R: ");
    nombre_printf(&a);
    printf("\r\n B: ");
    nombre_printf(&b);
    nombre_enleve(&a,&b);
    printf("\r\n R: ");
    nombre_printf(&a);

    //vec_reserve(&lapile,1);

    vec_push(&lapile,1);
    vec_push(&lapile,2);
    vec_push(&lapile,3);
    vec_push(&lapile,12);
    vec_push(&lapile,21);
    vec_push(&lapile,30);
    vec_front_add(&lapile,3);
    while(lapile.count)
    {
        vec_pop(&lapile,voyons);
    }
        */
    
    
    
    
    if(argc < 2) {
        mg_test_vulkan();
        return 0;
        }
        
    return decode(argc, arv);
}