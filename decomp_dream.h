#define BOOL_POOL_CAP 4096
#include "vm_emu.h"

typedef enum {
    BOOL_TRUE,
    BOOL_FALSE,
    BOOL_ATOM,
    BOOL_AND,
    BOOL_OR
} BoolExprType;

typedef struct BoolExpr {
    BoolExprType     type;
    OPERATION        atom;      // Si BOOL_ATOM
    bool             negated;   // Si BOOL_ATOM : true -> !atom
    struct BoolExpr *left;      // Si BOOL_AND / BOOL_OR
    struct BoolExpr *right;
} BoolExpr;

typedef struct {
    BoolExpr nodes[BOOL_POOL_CAP];
    size_t   count;
} BoolPool;

// Allocation linéaire O(1) sans malloc/calloc
static BoolExpr *pool_alloc(BoolPool *pool) {
    if (pool->count >= BOOL_POOL_CAP) {
        // Sécurité : retourne le dernier slot (ou tu peux doubler un buffer dynamique)
        return &pool->nodes[BOOL_POOL_CAP - 1];
    }
    BoolExpr *e = &pool->nodes[pool->count++];
    memset(e, 0, sizeof(BoolExpr));
    return e;
}

static BoolExpr *bool_const(BoolPool *pool, bool val) {
    // Nodes 0 et 1 sont réservés en permanence pour FALSE et TRUE !
    return &pool->nodes[val ? 1 : 0];
}

static void bool_pool_init(BoolPool *pool) {
    pool->count = 2;
    memset(pool->nodes, 0, sizeof(BoolExpr) * 2);
    (pool->nodes + 0)->type = BOOL_FALSE;
    (pool->nodes + 1)->type = BOOL_TRUE;
}

static BoolExpr *bool_atom(BoolPool *pool, OPERATION op, bool negated) {
    BoolExpr *e = pool_alloc(pool);
    e->type    = BOOL_ATOM;
    e->atom    = op;
    e->negated = negated;
    return e;
}

static BoolExpr *bool_and(BoolPool *pool, BoolExpr *l, BoolExpr *r) {
    BoolExpr *e = pool_alloc(pool);
    e->type  = BOOL_AND;
    e->left  = l;
    e->right = r;
    return e;
}

static BoolExpr *bool_or(BoolPool *pool, BoolExpr *l, BoolExpr *r) {
    BoolExpr *e = pool_alloc(pool);
    e->type  = BOOL_OR;
    e->left  = l;
    e->right = r;
    return e;
}

static bool same_cond_atom(OPERATION a, OPERATION b) {
    return (a.op == b.op) && same_var(a.in0, b.in0) && same_var(a.in1, b.in1);
}

static bool bool_equal(const BoolExpr *a, const BoolExpr *b) {
    if (a == b) return true;
    if (!a || !b || a->type != b->type) return false;
    if (a->type == BOOL_TRUE || a->type == BOOL_FALSE) return true;
    if (a->type == BOOL_ATOM) {
        return (a->negated == b->negated) && same_cond_atom(a->atom, b->atom);
    }
    return bool_equal(a->left, b->left) && bool_equal(a->right, b->right);
}

static bool bool_is_negation(const BoolExpr *a, const BoolExpr *b) {
    if (!a || !b) return false;
    if (a->type == BOOL_TRUE  && b->type == BOOL_FALSE) return true;
    if (a->type == BOOL_FALSE && b->type == BOOL_TRUE)  return true;
    if (a->type == BOOL_ATOM  && b->type == BOOL_ATOM) {
        return (a->negated != b->negated) && same_cond_atom(a->atom, b->atom);
    }
    return false;
}

// Simplifie et retourne un nœud immuable dans la pool
static BoolExpr *simplify_bool(BoolPool *pool, BoolExpr *e) {
    if (!e) return NULL;
    if (e->type != BOOL_AND && e->type != BOOL_OR) return e;

    BoolExpr *L = simplify_bool(pool, e->left);
    BoolExpr *R = simplify_bool(pool, e->right);

    if (e->type == BOOL_AND) {
        if (L->type == BOOL_FALSE || R->type == BOOL_FALSE) return bool_const(pool, false);
        if (L->type == BOOL_TRUE)  return R;
        if (R->type == BOOL_TRUE)  return L;
        if (bool_equal(L, R))      return L;
        if (bool_is_negation(L, R)) return bool_const(pool, false);
    } else { // BOOL_OR
        if (L->type == BOOL_TRUE || R->type == BOOL_TRUE) return bool_const(pool, true);
        if (L->type == BOOL_FALSE) return R;
        if (R->type == BOOL_FALSE) return L;
        if (bool_equal(L, R))      return L;
        if (bool_is_negation(L, R)) return bool_const(pool, true);

        // Absorption : !A || (A && B) -> !A || B
        if (R->type == BOOL_AND && bool_is_negation(L, R->left)) {
            return simplify_bool(pool, bool_or(pool, L, R->right));
        }
        if (R->type == BOOL_AND && bool_is_negation(L, R->right)) {
            return simplify_bool(pool, bool_or(pool, L, R->left));
        }
    }

    if (L == e->left && R == e->right) return e;
    return (e->type == BOOL_AND) ? bool_and(pool, L, R) : bool_or(pool, L, R);
}

// Évalue partiellement en supposant `pivot == pivot_val` (zéro clone, zéro free !)
static BoolExpr *bool_restrict(BoolPool *pool, BoolExpr *e, OPERATION pivot, bool pivot_val) {
    if (!e || e->type == BOOL_TRUE || e->type == BOOL_FALSE) return e;

    if (e->type == BOOL_ATOM) {
        if (same_cond_atom(e->atom, pivot)) {
            bool effective = e->negated ? !pivot_val : pivot_val;
            return bool_const(pool, effective);
        }
        return e; // Partage direct du pointeur immuable !
    }

    BoolExpr *l = bool_restrict(pool, e->left, pivot, pivot_val);
    BoolExpr *r = bool_restrict(pool, e->right, pivot, pivot_val);
    if (l == e->left && r == e->right) return e;
    return simplify_bool(pool, (e->type == BOOL_AND) ? bool_and(pool, l, r) : bool_or(pool, l, r));
}

static bool find_first_atom(const BoolExpr *e, OPERATION *out_atom) {
    if (!e) return false;
    if (e->type == BOOL_ATOM) {
        *out_atom = e->atom;
        return true;
    }
    if (e->type == BOOL_AND || e->type == BOOL_OR) {
        return find_first_atom(e->left, out_atom) || find_first_atom(e->right, out_atom);
    }
    return false;
}

// Récupère l'opération de comparaison qui alimente le CBRANCH d'un bloc
static OPERATION extract_branch_cond(const BasicBlock *blk) {
    OPERATION empty = {0};
    if (blk->ir.count < 2) return empty;
    const OPERATION *br = &blk->ir.data[blk->ir.count - 1];
    if (br->op != UOP_CBRANCH) return empty;

    // Cherche l'instruction qui produit br->in0
    int cond_idx = -1;
    for (int i = (int)blk->ir.count - 2; i >= 0; i--) {
        if (blk->ir.data[i].op == UOP_NOP) continue;
        if (same_var(blk->ir.data[i].out, br->in0)) {
            cond_idx = i;
            break;
        }
    }
    if (cond_idx < 0) return empty;

    OPERATION cond = blk->ir.data[cond_idx];

    // Cas spécifique UOP_DBRA : loop_ok = XOR(is_end, 1) où is_end = EQ(reg, 0xFFFF)
    if (cond.op == UOP_XOR && is_const_val(cond.in1, 1)) {
        for (int j = cond_idx - 1; j >= 0; j--) {
            if (blk->ir.data[j].op == UOP_NOP) continue;
            if (same_var(blk->ir.data[j].out, cond.in0) && blk->ir.data[j].op == UOP_EQ) {
                OPERATION neq = blk->ir.data[j];
                neq.op = UOP_NEQ;
                return neq;
            }
        }
    }

    return cond;
}

static void compute_reaching_conditions(BoolPool *pool, const BlockList *blocks,
                                        int start, int end, BoolExpr **reach) {
    for (int b = start; b < end; b++) reach[b] = bool_const(pool, false);
    reach[start] = bool_const(pool, true);

    for (int b = start; b < end; b++) {
        if (reach[b]->type == BOOL_FALSE) continue;
        const BasicBlock *blk = &blocks->data[b];

        if (blk->next_branch != -1 && blk->next_fallthrough != -1) {
            OPERATION cond = extract_branch_cond(blk);
            BoolExpr *c_true  = bool_atom(pool, cond, false);
            BoolExpr *c_false = bool_atom(pool, cond, true);

            int bt = blk->next_branch;
            int bf = blk->next_fallthrough;
            if (bt > b && bt < end) {
                reach[bt] = simplify_bool(pool, bool_or(pool, reach[bt], bool_and(pool, reach[b], c_true)));
            }
            if (bf > b && bf < end) {
                reach[bf] = simplify_bool(pool, bool_or(pool, reach[bf], bool_and(pool, reach[b], c_false)));
            }
        } else {
            int next = (blk->next_branch != -1) ? blk->next_branch : blk->next_fallthrough;
            if (next > b && next < end) {
                reach[next] = simplify_bool(pool, bool_or(pool, reach[next], reach[b]));
            }
        }
    }
}



