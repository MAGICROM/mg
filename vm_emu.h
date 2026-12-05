#pragma once
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <stddef.h>
#include <string.h>
#include <ctype.h>
#include "mg_utils.h"

/* =========================================================================
 * A0. REGISTRE ET VARIABLE
 * ========================================================================= */

enum {
    MAX_OPERANDS = 4,
    OP_DST       = 0,
    OP_SRC       = 1
};

const char *REG_NAMES[] = {
    "",
    "rax", "rcx", "rdx", "rbx", "rsp", "rbp", "rsi", "rdi",
    "r8",  "r9",  "r10", "r11", "r12", "r13", "r14", "r15",
    "eax", "ecx", "edx", "ebx", "esp", "ebp", "esi", "edi",
    "r8d", "r9d", "r10d", "r11d", "r12d", "r13d", "r14d", "r15d",
    "rip",
    // --- Motorola 68000 (les 18 registres) ---
    "d0", "d1", "d2", "d3", "d4", "d5", "d6", "d7",
    "a0", "a1", "a2", "a3", "a4", "a5", "a6", "sp",
    "pc", "sr",
    // --- MOS 6502 ---
    "X", "Y", "A",
    // --- Arduino AVR (r0..r31 + sp) ---
    "r0",  "r1",  "r2",  "r3",  "r4",  "r5",  "r6",  "r7",
    "r8",  "r9",  "r10", "r11", "r12", "r13", "r14", "r15",
    "r16", "r17", "r18", "r19", "r20", "r21", "r22", "r23",
    "r24", "r25", "r26", "r27", "r28", "r29", "r30", "r31",
    "sp",
    // --- Drapeaux universels ---
    "Z", "N", "C", "V",
    "BOOM"
};

typedef enum {
    REG_NONE = 0,
    // --- INTEL x86-64 ---
    REG_RAX, REG_RCX, REG_RDX, REG_RBX, REG_RSP, REG_RBP, REG_RSI, REG_RDI,
    REG_R8,  REG_R9,  REG_R10, REG_R11, REG_R12, REG_R13, REG_R14, REG_R15,
    REG_EAX, REG_ECX, REG_EDX, REG_EBX, REG_ESP, REG_EBP, REG_ESI, REG_EDI,
    REG_R8D, REG_R9D, REG_R10D, REG_R11D, REG_R12D, REG_R13D, REG_R14D, REG_R15D,
    REG_RIP, 
    // --- MOTOROLA 68000 ---
    REG_D0, REG_D1, REG_D2, REG_D3, REG_D4, REG_D5, REG_D6, REG_D7,
    REG_A0, REG_A1, REG_A2, REG_A3, REG_A4, REG_A5, REG_A6, REG_A7,
    REG_M68K_PC, REG_SR, 
    // --- MOS 6502 ---
    REG_6502_X, REG_6502_Y, REG_6502_A, REG_6502_S,
    // --- Arduino AVR ---
    REG_AVR_R0,  REG_AVR_R1,  REG_AVR_R2,  REG_AVR_R3,  REG_AVR_R4,  REG_AVR_R5,  REG_AVR_R6,  REG_AVR_R7,
    REG_AVR_R8,  REG_AVR_R9,  REG_AVR_R10, REG_AVR_R11, REG_AVR_R12, REG_AVR_R13, REG_AVR_R14, REG_AVR_R15,
    REG_AVR_R16, REG_AVR_R17, REG_AVR_R18, REG_AVR_R19, REG_AVR_R20, REG_AVR_R21, REG_AVR_R22, REG_AVR_R23,
    REG_AVR_R24, REG_AVR_R25, REG_AVR_R26, REG_AVR_R27, REG_AVR_R28, REG_AVR_R29, REG_AVR_R30, REG_AVR_R31,
    REG_AVR_SP,
    // --- Drapeaux universels ---
    REG_FLAG_Z, REG_FLAG_N, REG_FLAG_C, REG_FLAG_V, 
    REG_COUNT
} RegID;

/* =========================================================================
 * A0. EMULATEUR
 * ========================================================================= */

/* =========================================================================
 * A0a VARIABLE
 * ========================================================================= */

 typedef enum { SPACE_CONST, SPACE_REG, SPACE_RAM, SPACE_TEMP } SpaceType;

typedef struct {
    uint8_t  space;   // CONST, REG, RAM ou TEMP
    uint8_t  size;    // 1, 2, 4 ou 8 octets
    uint64_t data;  // Valeur immédiate (CONST), index registre (REG), ou adresse (RAM)
} VARIABLE;

// =========================================================================
// A0b MICRO-OPÉRATIONS ATOMIQUES (Exécutées directement par la VM)
// =========================================================================

typedef enum {
    
    UOP_NOP = 0, // Ne rien faire

    // --- Transfert & Mémoire ---
    UOP_COPY,    // out = in0
    UOP_LOAD,    // out = RAM[in0]
    UOP_STORE,   // RAM[in0] = in1

    // --- Arithmétique ---
    UOP_ADD,     // out = in0 + in1
    UOP_SUB,     // out = in0 - in1
    UOP_MUL,     // out = in0 * in1
    UOP_DIV,     // out = in0 / in1 (non signé)
    UOP_SDIV,    // out = (int64_t)in0 / (int64_t)in1 (signé)
    UOP_REM,     // out = in0 % in1 (non signé)
    UOP_SREM,    // out = (int64_t)in0 % (int64_t)in1 (signé)

    // --- Logique & Décalages ---
    UOP_AND,     // out = in0 & in1
    UOP_OR,      // out = in0 | in1
    UOP_XOR,     // out = in0 ^ in1
    UOP_SHL,     // out = in0 << in1
    UOP_SHR,     // out = in0 >> in1 (logique)
    UOP_SAR,     // out = (int64_t)in0 >> in1 (arithmétique, conserve le signe)

    // --- Comparaison & Drapeaux ---
    UOP_EQ,      // out = (in0 == in1)
    UOP_LT,      // out = (in0 < in1) (non signé -> Carry)
    UOP_SLT,     // out = ((int64_t)in0 < (int64_t)in1) (signé -> Negative)

    // --- Contrôle de flux ---
    UOP_JMP,     // pc = in0; return;
    UOP_CBRANCH, // if (in0 != 0) { pc = in1; return; }
    UOP_SCARRY,  // out = overflow signé de (in0 + in1) -> Flag V
    UOP_SBORROW, // out = overflow signé de (in0 - in1) -> Flag V

    // --- reconstruit les comparaisons directes ---
    UOP_NEQ,     // out = (in0 != in1)
    UOP_SLTE,    // out = ((int64_t)in0 <= (int64_t)in1)
    UOP_SGT,     // out = ((int64_t)in0 > (int64_t)in1)
    UOP_SGE,     // out = ((int64_t)in0 >= (int64_t)in1)

    // =========================================================================
    // 2. OPCODES COMPOSITES DE LEXIQUE (Dépliés par le Lifter en UOP atomiques)
    // =========================================================================
    UOP_LEA,     // Calcul d'adresse effective sans déréférencer la mémoire
    UOP_CMP,     // Soustraction sans écriture du résultat (met à jour Z, N, C)
    UOP_TEST,    // Comparaison à 0 (met à jour Z, N)

    // --- Pile & Sous-routines ---
    UOP_PUSH,    // SP -= size; RAM[SP] = in0
    UOP_POP,     // out = RAM[SP]; SP += size
    UOP_CALL,    // Push return_addr; JMP in0
    UOP_RET,     // Pop return_addr; JMP return_addr

    // --- Branchements conditionnels matériels (lus depuis les flags Z, N, C) ---
    UOP_JB, 
    UOP_JAE,
    UOP_JBE,
    UOP_JA,
    UOP_JE,
    UOP_JNE,     // Saut si Z == 0 (bne / jne)
    UOP_JL,      // Saut si signé < (blt / jl)
    UOP_JGE,     // Saut si signé >= (bge / jge)
    UOP_JG,      // Saut si signé > (bgt / jg)
    UOP_JLE,     // Saut si signé <= (ble / jle)

    // --- Spécificités matérielles (68000 / x86 / 6502) ---
    UOP_SWAP,    // Échange mots haut/bas (swap 68000)
    UOP_EXT,     // Extension de signe (ext.w / ext.l / cbw / cwde)
    UOP_DBRA,    // Décrémente compteur et saute si != -1 (dbra 68000)
    UOP_TRAP,    // Interruption logicielle / exception CPU (brk, int, trap)
    UOP_DB       // Donnée brute non décodée (fallback)
} MicroOpCode;

typedef struct {
    uint8_t op;
    VARIABLE out;      // Destination
    VARIABLE in0;      // Source A
    VARIABLE in1;      // Source B
} OPERATION;
VEC_DEF(OPERATION, Instructions);

// =========================================================================
// A0c REGISTRES 
// =========================================================================

static inline VARIABLE var_const(uint8_t size, uint64_t val) {
    return (VARIABLE){ .space = SPACE_CONST, .size = size, .data = val };
}

#define VM_FLAG_SLOT 36
static inline VARIABLE var_reg(uint8_t size, uint16_t reg_id) {
    uint16_t slot = reg_id;
    uint8_t  actual_size = size;

    if (reg_id >= REG_EAX && reg_id <= REG_R15D) {
        slot = reg_id - REG_EAX;
        actual_size = 4;
    } else if (reg_id >= REG_RAX && reg_id <= REG_RIP) {
        slot = reg_id - REG_RAX;
    } else if (reg_id >= REG_D0 && reg_id <= REG_SR) {
        slot = reg_id - REG_D0;
    } else if (reg_id >= REG_6502_X && reg_id <= REG_6502_A) {
        slot = reg_id - REG_6502_X;
    } else if (reg_id >= REG_AVR_R0 && reg_id <= REG_AVR_SP) {
        slot = reg_id - REG_AVR_R0;        // AVR -> slots 0..32
    } else if (reg_id >= REG_FLAG_Z && reg_id <= REG_FLAG_V) {
    slot = VM_FLAG_SLOT + (reg_id - REG_FLAG_Z);
}

    return (VARIABLE){ .space = SPACE_REG, .size = actual_size, .data = slot * 8 };
}

static inline VARIABLE var_temp(uint8_t size, uint16_t temp_id) {
    return (VARIABLE){ .space = SPACE_TEMP, .size = size, .data = temp_id * 8 };
}

static inline void emit_op(Instructions *ir, uint8_t op, VARIABLE out, VARIABLE in0, VARIABLE in1) {
    vec_push(ir, ((OPERATION){ .op = op, .out = out, .in0 = in0, .in1 = in1 }));
}

// Helper pour obtenir le bit de signe selon la taille en octets (1, 2, 4 ou 8)
static inline uint64_t sign_bit(uint8_t size) {
    return 1ULL << ((size * 8) - 1);
}

// Helper pour masquer la valeur à la bonne taille (8, 16, 32 ou 64 bits)
static inline uint64_t mask_val(uint64_t val, uint8_t size) {
    if (size >= 8) return val;
    return val & ((1ULL << (size * 8)) - 1);
}

// SCARRY(a, b) : Overflow signé pour a + b (équivalent INT_SCARRY de Ghidra)
static inline uint8_t eval_scarry(uint64_t a, uint64_t b, uint8_t size) {
    uint64_t sbit = sign_bit(size);
    uint64_t res  = a + b;
    // Overflow si a et b ont le même signe, et que res a un signe opposé
    return (((a ^ res) & (b ^ res)) & sbit) != 0 ? 1 : 0;
}

// SBORROW(a, b) : Overflow signé pour a - b (équivalent INT_SBORROW de Ghidra)
static inline uint8_t eval_sborrow(uint64_t a, uint64_t b, uint8_t size) {
    uint64_t sbit = sign_bit(size);
    uint64_t res  = a - b;
    // Overflow si a et b ont des signes opposés, et que res a un signe opposé à a
    return (((a ^ b) & (a ^ res)) & sbit) != 0 ? 1 : 0;
}

// =========================================================================
// A0d INTERRUPTIONS AND CLOCK #define VM_USE_IRQ_AND_TIME pour activer
// =========================================================================

#ifdef VM_USE_IRQ_AND_CLOCK
#define NO_IRQ_ACTIVE 64 // Priorité la plus basse possible (exécution normale du code principal)

#include "mp_thread.h"

typedef struct {
    atomic_uint_fast64_t pending_mask; // Chaque bit actif représente une IRQ en attente
    uint64_t vector_table[64];         // Table de correspondance : ligne IRQ -> adresse vecteur
} IRQ_CONTROLLER;

void vm_raise_irq(IRQ_CONTROLLER *ctrl, uint8_t irq_line) {
    if (irq_line >= 64) return;
    uint64_t bit = (1ULL << irq_line);
    
    // Lève le bit atomiquement (1 seule instruction CPU : LOCK BTS ou LOCK OR sur x86)
    atomic_fetch_or_explicit(&ctrl->pending_mask, bit, memory_order_release);
}

bool vm_take_highest_priority_irq(IRQ_CONTROLLER *ctrl, uint64_t *out_vector) {
    uint64_t mask = atomic_load_explicit(&ctrl->pending_mask, memory_order_acquire);

    while (mask != 0) {
        // Trouve l'index du bit à 1 le plus bas (0 = plus haute priorité) en O(1)
        int highest_irq = __builtin_ctzll(mask);
        uint64_t bit = (1ULL << highest_irq);

        // Acquitter atomiquement uniquement ce bit précis
        if (atomic_compare_exchange_weak_explicit(
                &ctrl->pending_mask, &mask, mask & ~bit,
                memory_order_acquire, memory_order_relaxed)) {
            
            *out_vector = ctrl->vector_table[highest_irq];
            return true;
        }
        // Si un autre thread a ajouté une IRQ plus prioritaire entre-temps, 'mask' est mis à jour et on reboucle
    }
    return false;
}

typedef struct {
    atomic_uint_fast64_t pending_mask;
    uint64_t vector_table[64];  // <-- Taille [64] explicite
    uint8_t  current_prio;
    uint8_t  prio_stack[64];    // <-- Taille [64] explicite (max 64 niveaux d'imbrication)
    uint8_t  stack_depth;
} NVIC_CONTROLLER;

bool vm_try_enter_nested_irq(NVIC_CONTROLLER *ctrl, uint64_t *out_vector) {
    uint64_t mask = atomic_load_explicit(&ctrl->pending_mask, memory_order_acquire);

    while (mask != 0) {
        int highest_irq = __builtin_ctzll(mask);

        // RÈGLE D'IMBRICATION : Si l'IRQ en attente n'est pas STRICTEMENT plus prioritaire
        // que celle en cours (index plus petit), elle reste en attente !
        if (highest_irq >= ctrl->current_prio) {
            return false;
        }

        uint64_t bit = (1ULL << highest_irq);
        if (atomic_compare_exchange_weak_explicit(
                &ctrl->pending_mask, &mask, mask & ~bit,
                memory_order_acquire, memory_order_relaxed)) {
            
            // Sauvegarder l'ancienne priorité et passer au nouveau niveau
            ctrl->prio_stack[ctrl->stack_depth++] = ctrl->current_prio;
            ctrl->current_prio = (uint8_t)highest_irq;

            *out_vector = ctrl->vector_table[highest_irq];
            return true;
        }
    }
    return false;
}

void vm_exit_irq(NVIC_CONTROLLER *ctrl) {
    if (ctrl->stack_depth > 0) {
        ctrl->current_prio = ctrl->prio_stack[--ctrl->stack_depth];
    } else {
        ctrl->current_prio = NO_IRQ_ACTIVE; // Retour au programme principal
    }
}

// =========================================================================
// TIME
// =========================================================================

typedef struct {
    // ... vos champs existants (regs, ram, pc, halted...)
    NVIC_CONTROLLER nvic;
    bool sleeping;           // Mis à true par l'instruction HLT/WFI
    
    // Uniquement utilisés pendant le sommeil :
    mp_mutex_t sleep_mtx;
    mp_cond_t sleep_cnd;
} QUARTZ;

#endif

// =========================================================================
// A1 VIRTUAL PROCESSING UNIT
// =========================================================================

//Architecture processeur
typedef struct {
    uint8_t  ptr_size; // 4 (68000), 8 (x86_64), 2 (6502)
    uint16_t sp_reg;   // REG_A7 (68000), REG_RSP (x86_64)
    uint16_t reg_base; // REG_D0 (68000), REG_RAX (x86_64), REG_6502_X (6502)

    uint16_t ret_reg;
} ARCH_LIFT_INFO;

//Virtual core
typedef struct {
    uint8_t  regs[64 * 8];     // Tous les registres + flags du CPU (D0..D7, A0..A7, SR ou A, X, Y, P)
    uint8_t  temps[256];    // Registres temporaires d'une instruction
    uint8_t *ram;           // Mémoire principale
    size_t   ram_size;
    uint64_t pc;            // Program Counter
    bool     big_endian;    // true pour 68000, false pour 6502/x86
    bool     halted;        // Halt process
    
#ifdef VM_USE_IRQ_AND_TIME
    NVIC_CONTROLLER nvic;       // Contrôleur d'interruptions prioritaire et imbriqué
    bool            sleeping;   // Mis à true par l'instruction HLT / WFI
    mp_mutex_t      sleep_mtx;  // Verrou pour l'attente conditionnelle (0 % CPU)
    mp_cond_t       sleep_cnd;  // Signal de réveil envoyé par vm_raise_irq()
#endif

} VIRTUAL_MACHINE;

// =========================================================================
// A2 PROCESSEUR READ
// =========================================================================

static uint64_t vm_read(const VIRTUAL_MACHINE *vm, VARIABLE v) {
    if (v.size == 0) return 0;
    if (v.space == SPACE_CONST) return v.data;

    const uint8_t *mem = (v.space == SPACE_REG)  ? vm->regs  :
                         (v.space == SPACE_TEMP) ? vm->temps : vm->ram;
    size_t max_len     = (v.space == SPACE_REG)  ? sizeof(vm->regs)  :
                         (v.space == SPACE_TEMP) ? sizeof(vm->temps) : vm->ram_size;

    if (v.data + v.size > max_len) return 0; // Sécurité anti-débordement

    uint64_t val = 0;
    for (uint8_t i = 0; i < v.size; i++) {
        uint8_t b = mem[v.data + i];
        val = vm->big_endian ? ((val << 8) | b) : (val | ((uint64_t)b << (i * 8)));
    }
    return val;
}

// =========================================================================
// A3 PROCESSEUR WRITE
// =========================================================================

static void vm_write(VIRTUAL_MACHINE *vm, VARIABLE v, uint64_t val) {
    if (v.size == 0 || v.space == SPACE_CONST) return;

    uint8_t *mem   = (v.space == SPACE_REG)  ? vm->regs  :
                     (v.space == SPACE_TEMP) ? vm->temps : vm->ram;
    size_t max_len = (v.space == SPACE_REG)  ? sizeof(vm->regs)  :
                     (v.space == SPACE_TEMP) ? sizeof(vm->temps) : vm->ram_size;

    if (v.data + v.size > max_len) return;

    for (uint8_t i = 0; i < v.size; i++) {
        uint8_t shift = vm->big_endian ? ((v.size - 1 - i) * 8) : (i * 8);
        mem[v.data + i] = (uint8_t)((val >> shift) & 0xFF);
    }
}

// =========================================================================
// A4 PROCESSEUR FETCH AND EXECUTE
// =========================================================================

void vm_exec_ir(VIRTUAL_MACHINE *vm, const Instructions *ir, uint8_t ins_size) {
    memset(vm->temps, 0, sizeof(vm->temps));
    vm->pc += ins_size; // Avance par défaut à l'instruction suivante

    for (size_t i = 0; i < ir->count; i++) {
        const OPERATION *op = &ir->data[i];
        uint64_t a = vm_read(vm, op->in0);
        uint64_t b = vm_read(vm, op->in1);

        // Extension de signe propre pour UOP_SLT et UOP_SAR selon la largeur de in0 (1, 2, 4 ou 8 octets)
        int64_t sa = (op->in0.size == 1) ? (int8_t)a  :
                     (op->in0.size == 2) ? (int16_t)a :
                     (op->in0.size == 4) ? (int32_t)a : (int64_t)a;
        int64_t sb = (op->in1.size == 1) ? (int8_t)b  :
                     (op->in1.size == 2) ? (int16_t)b :
                     (op->in1.size == 4) ? (int32_t)b : (int64_t)b;

        switch (op->op) {
            case UOP_NOP:   break;
            case UOP_COPY:  vm_write(vm, op->out, a); break;
            case UOP_LOAD:  vm_write(vm, op->out, vm_read(vm, (VARIABLE){ SPACE_RAM, op->out.size, a })); break;
            case UOP_STORE: vm_write(vm, (VARIABLE){ SPACE_RAM, op->in1.size, a }, b); break;

            case UOP_ADD:   vm_write(vm, op->out, a + b); break;
            case UOP_SUB:   vm_write(vm, op->out, a - b); break;
            case UOP_MUL:   vm_write(vm, op->out, a * b); break;
            case UOP_DIV:   if (b == 0) { vm->halted = true; return; } vm_write(vm, op->out, a / b); break;
            case UOP_SDIV:  if (b == 0) { vm->halted = true; return; } vm_write(vm, op->out, (uint64_t)(sa / sb)); break;
            case UOP_REM:   if (b == 0) { vm->halted = true; return; } vm_write(vm, op->out, a % b); break;
            case UOP_SREM:  if (b == 0) { vm->halted = true; return; } vm_write(vm, op->out, (uint64_t)(sa % sb)); break;

            case UOP_AND:   vm_write(vm, op->out, a & b); break;
            case UOP_OR:    vm_write(vm, op->out, a | b); break;
            case UOP_XOR:   vm_write(vm, op->out, a ^ b); break;
            case UOP_SHL:   vm_write(vm, op->out, a << b); break;
            case UOP_SHR:   vm_write(vm, op->out, a >> b); break;
            case UOP_SAR:   vm_write(vm, op->out, (uint64_t)(sa >> b)); break;

            case UOP_NEQ:   vm_write(vm, op->out, a != b  ? 1 : 0); break;
            case UOP_SLTE:  vm_write(vm, op->out, sa <= sb ? 1 : 0); break;
            case UOP_SGT:   vm_write(vm, op->out, sa > sb  ? 1 : 0); break;
            case UOP_SGE:   vm_write(vm, op->out, sa >= sb ? 1 : 0); break;
            case UOP_EQ:    vm_write(vm, op->out, a == b ? 1 : 0); break;
            case UOP_LT:    vm_write(vm, op->out, a < b  ? 1 : 0); break;
            case UOP_SLT:   vm_write(vm, op->out, sa < sb ? 1 : 0); break;
            case UOP_SCARRY:  vm_write(vm, op->out, eval_scarry(a, b, op->in0.size)); break;
            case UOP_SBORROW: vm_write(vm, op->out, eval_sborrow(a, b, op->in0.size)); break;

            case UOP_JMP:     vm->pc = a; return;
            case UOP_CBRANCH: if (a != 0) { vm->pc = b; return; } break;
        }
    }
}

// =========================================================================
// A4 DECODE
// =========================================================================

// Lecture générique d'un Varnode (1, 2, 4 ou 8 octets)
static uint64_t read_vn(VIRTUAL_MACHINE *vm, VARIABLE v) {
    if (v.space == SPACE_CONST) return v.data;
    uint8_t *buf = (v.space == SPACE_REG) ? vm->regs : (v.space == SPACE_TEMP) ? vm->temps : vm->ram;
    uint64_t val = 0;
    for (uint8_t i = 0; i < v.size; i++) {
        uint8_t b = buf[v.data + i];
        val = vm->big_endian ? ((val << 8) | b) : (val | ((uint64_t)b << (i * 8)));
    }
    return val;
}

// Écriture générique dans un Varnode
static void write_vn(VIRTUAL_MACHINE *vm, VARIABLE v, uint64_t val) {
    if (v.space == SPACE_CONST) return;
    uint8_t *buf = (v.space == SPACE_REG) ? vm->regs : (v.space == SPACE_TEMP) ? vm->temps : vm->ram;
    for (uint8_t i = 0; i < v.size; i++) {
        uint8_t shift = vm->big_endian ? ((v.size - 1 - i) * 8) : (i * 8);
        buf[v.data + i] = (uint8_t)((val >> shift) & 0xFF);
    }
}

// Exécution d'une liste de micro-opérations (1 instruction CPU)
void emu_step_uops(VIRTUAL_MACHINE *vm, const OPERATION *uops, size_t count) {
    for (size_t i = 0; i < count; i++) {
        const OPERATION *u = &uops[i];
        uint64_t a = read_vn(vm, u->in0);
        uint64_t b = read_vn(vm, u->in1);

        switch (u->op) {
            case UOP_COPY:    write_vn(vm, u->out, a); break;
            case UOP_LOAD:    write_vn(vm, u->out, read_vn(vm, (VARIABLE){ SPACE_RAM, u->out.size, a })); break;
            case UOP_STORE:   write_vn(vm, (VARIABLE){ SPACE_RAM, u->in1.size, a }, b); break;

            case UOP_ADD:     write_vn(vm, u->out, a + b); break;
            case UOP_SUB:     write_vn(vm, u->out, a - b); break;
            case UOP_MUL:     write_vn(vm, u->out, a * b); break;
            case UOP_AND:     write_vn(vm, u->out, a & b); break;
            case UOP_OR:      write_vn(vm, u->out, a | b); break;
            case UOP_XOR:     write_vn(vm, u->out, a ^ b); break;
            case UOP_SHL:     write_vn(vm, u->out, a << b); break;
            case UOP_SHR:     write_vn(vm, u->out, a >> b); break;

            case UOP_EQ:      write_vn(vm, u->out, a == b); break;
            case UOP_LT:      write_vn(vm, u->out, a < b); break;
            case UOP_SLT:     write_vn(vm, u->out, (int64_t)a < (int64_t)b); break;

            case UOP_JMP:     vm->pc = a; return;
            case UOP_CBRANCH: if (b != 0) { vm->pc = a; return; } break;
        }
    }
}

/* =========================================================================
 * 1. ENUMS NUMÉRIQUES & STRUCTURES IR
 * ========================================================================= */

typedef enum {
    FMT_UNKNOWN = 0,
    FMT_ELF,          // .o, .so ou exécutable Linux/BSD
    FMT_PE,           // .exe, .dll, .sys Windows (en-tête MZ + PE\0\0)
    FMT_COFF,         // .obj Windows (sans en-tête MZ)
    FMT_AMIGA_HUNK,   // Exécutable ou objet AmigaOS (68000)
    FMT_MACHO,        // Binaire macOS / iOS
    FMT_IHEX,
    FMT_RAW         
} FileFormat;

typedef enum {
    ARCH_UNKNOWN = 0,
    ARCH_X86,         // 32-bit x86
    ARCH_X86_64,      // 64-bit x86_64
    ARCH_M68K,        // Motorola 68000 / 68020+
    ARCH_ARM64,
    ARCH_6502,        // AArch64
    ARCH_AVR
} ArchType;

typedef enum {
    OP_NONE = 0, 
// Data 
    OP_DB,
    OP_MOV, 
// Return 
    OP_NOP, 
    OP_RET, 
// Stack 
    OP_PUSH, 
    OP_POP,
    OP_LEA, 
// Arithmetics
    OP_AND, 
    OP_OR, 
    OP_XOR, 
    
    OP_ADD, 
    OP_SUB,
    OP_MUL, 
    OP_DIV, 
    
    OP_CMP, 
    OP_TEST,
// JUMP
    OP_CALL, 
    OP_JMP, 
    OP_JE, 
    OP_JNE, 
    OP_JG, 
    OP_JLE, 
    OP_JL, 
    OP_JGE, 
    OP_MOVSX, 
    OP_SHL,
    OP_SAR, 
    OP_TRAP
} OpcodeID;

typedef enum {
    OPER_NONE = 0,
    OPER_REG,
    OPER_IMM,
    OPER_ADDR,
    OPER_MEM,
    OPER_MEM_PREDEC,
    OPER_MEM_POSTINC,
    OPER_MEM_IND
} OperandType;

typedef enum {
    ENC_NONE = 0,
    ENC_MODRM_REG,      // Champ 'reg' de ModR/M
    ENC_MODRM_RM,       // Champ 'r/m' de ModR/M
    ENC_OP_REG,         // Registre dans les 3 bits bas de l'opcode (0x50+r, 0xB8+r)
    ENC_IMM8,           // Immédiat signé 8 bits
    ENC_IMM32,          // lit un int32_t (4 octets) même si is_64bit est vrai (pour 0xC7).
    ENC_IMM32_64,       // Immédiat 32 bits ou 64 bits (selon REX.W)
    ENC_REL8,           // Saut relatif 8 bits
    ENC_REL32,          // Saut relatif 32 bits
    ENC_OP_REG_VAR,      //comme ENC_OP_REG, mais passe is_64bit à x86_reg_id (pour 0xB8..0xBF, qui fait mov eax, imm32 sans REX.W et mov rax, imm64 avec REX.W). 
    
    ENC_M68K_EA_SRC, 
    ENC_M68K_EA_DST,
    ENC_M68K_DN,
    ENC_M68K_AN,
    ENC_M68K_AN_SRC,
    ENC_M68K_IMM8_Q,
    ENC_M68K_IMM8,   
    ENC_M68K_IMM16,
    ENC_M68K_IMM32,
    ENC_M68K_MOVEQ,
    ENC_M68K_REL,
    ENC_M68K_REL16,
    ENC_M68K_DN_SRC,
    ENC_M68K_REGMASK,
    ENC_M68K_SHIFT_IMM,
    
    ENC_6502_ABS,
    ENC_6502_IND,
    ENC_6502_REL,
    ENC_6502_IMM,
    ENC_6502_ZP,
    ENC_6502_ZPX,
    ENC_6502_ZPY,   // Zero Page,Y : $zp,Y (2 octets, pour ldx / stx)
    ENC_6502_ABSX,
    ENC_6502_ABSY,
    ENC_6502_A,
    ENC_6502_X,
    ENC_6502_Y,
    ENC_6502_SR,
    ENC_6502_C_0,
    ENC_6502_C_1,
    ENC_6502_SP,    // Registre pointeur de pile S (pour tsx / txs)
    ENC_6502_INDX,  // Indexed Indirect : ($zp,X) (2 octets)
    ENC_6502_INDY,  // Indirect Indexed : ($zp),Y (2 octets)
    ENC_AVR_REL12,
    ENC_AVR_REL7,
    ENC_AVR_RD16,
    ENC_AVR_RD,
    ENC_AVR_RR,
    ENC_AVR_K8,
    ENC_AVR_IO6,        
    ENC_AVR_BIT3,
    ENC_AVR_BIT3_INV,
    ENC_AVR_IO5  
} OperandEncoding;

enum { SEC_NAME_LEN = 16 , SYM_NAME_LEN = 64, NAME_LEN = 16, INFO_LEN = 128};

/* =========================================================================
 * B. STRUCTURES
 * ========================================================================= */

// Architecture
 typedef struct {
    FileFormat format;
    ArchType   arch;
    uint8_t    is_big_endian; // 0 = Little Endian, 1 = Big Endian
    uint8_t    is_64bit;      // 0 = 32-bit, 1 = 64-bit
} BinaryInfo;

// Parametre
typedef struct {
    bool implicit;
    uint8_t type;
    uint8_t base;
    uint8_t index;
    uint8_t scale;
    int64_t val;
} OPERAND;

// Vérifie si deux variables désignent le même registre ou temporaire
static bool same_var(VARIABLE a, VARIABLE b) {
    return a.space == b.space && a.data == b.data && a.size == b.size;
}

static bool is_flag_reg(VARIABLE v, uint32_t flag_id) {
    return v.space == SPACE_REG && v.data == var_reg(1, flag_id).data;
}

static bool is_any_flag(VARIABLE v) {
    return is_flag_reg(v, REG_FLAG_Z) || is_flag_reg(v, REG_FLAG_N) ||
           is_flag_reg(v, REG_FLAG_V) || is_flag_reg(v, REG_FLAG_C);
}

static bool is_const_val(VARIABLE v, uint64_t val) {
    return v.space == SPACE_CONST && v.data == val;
}

// Vérifie qu'un registre n'a pas été modifié entre idx_start et idx_end (exclus)
static bool is_var_unmodified(const Instructions *ir, VARIABLE v, int idx_start, int idx_end) {
    if (v.space == SPACE_CONST) return true;
    for (int i = idx_start + 1; i < idx_end; i++) {
        if (ir->data[i].op == UOP_NOP) continue;
        if (same_var(ir->data[i].out, v)) return false;
    }
    return true;
}

// Trouve la dernière instruction (avant 'before_idx') qui a écrit dans 'target'
static int find_last_def(const Instructions *ir, VARIABLE target, int before_idx) {
    if (target.space == SPACE_CONST) return -1;
    for (int i = before_idx - 1; i >= 0; i--) {
        if (ir->data[i].op == UOP_NOP) continue;
        if (same_var(ir->data[i].out, target)) return i;
    }
    return -1;
}

typedef struct {
    uint64_t     start_addr;       // Adresse de début du bloc
    uint64_t     end_addr;         // Adresse de fin (adresse de la dernière instruction + sa taille)
    Instructions ir;               // Toutes les micro-opérations du bloc fusionnées

    int          next_fallthrough; // Index du bloc suivant (branche FALSE ou suite séquentielle), -1 si fin
    int          next_branch;      // Index du bloc cible d'un JMP ou CBRANCH (branche TRUE), -1 si aucun

    int      *switch_targets;   // Indices des blocs cibles (case 0..N-1)
    int       switch_count;
    int       default_target;    // Bloc default (si une comparaison de borne précède)
VARIABLE  switch_var;
} BasicBlock;
VEC_DEF(BasicBlock, BlockList);