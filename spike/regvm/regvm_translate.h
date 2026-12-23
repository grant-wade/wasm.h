#ifndef REGVM_TRANSLATE_H
#define REGVM_TRANSLATE_H

/* What an operand stack entry stands for until an op needs it in a slot. */
enum {
    RV_E_TEMP,
    RV_E_LOCAL,
    RV_E_CONST,
    RV_E_OFFSET, /* slot + imm */
    RV_E_SCALED, /* index * scale */
    RV_E_INDEXED /* slot + index * scale + imm */
};

typedef struct rv_ent_t {
    uint8_t kind;
    uint8_t dirty; /* an i32 whose slot may have upper bits set */
    uint8_t is_64; /* width of a pending addition or multiplication */
    uint8_t bits;  /* if nonzero, the value is below 1 << bits */
    uint16_t scale;
    uint32_t slot;
    uint32_t index; /* slot of the index */
    uint64_t imm;   /* constant bits, or a sign-extended 32-bit addend */
} rv_ent_t;

typedef struct rv_ctl_t {
    uint8_t op;
    uint32_t height;
    uint32_t params;
    uint32_t results;
    uint32_t start;    /* loop: word index of the body */
    uint32_t fixups;   /* index + 1 of the first fixup to its end */
    uint32_t if_fixup; /* index + 1 of the fixup to its else body */
    uint32_t init_mark;
} rv_ctl_t;

typedef struct rv_fixup_t {
    uint32_t word; /* its upper half receives the distance from base */
    uint32_t base;
    uint32_t next;
} rv_fixup_t;

/* The slot each accumulator mirrors, or RV_NONE. */
typedef struct rv_accs_t {
    uint32_t i;
    uint32_t f64;
    uint32_t f32;
} rv_accs_t;

typedef enum { RV_C_INT, RV_C_F64, RV_C_F32 } rv_class_t;
enum { RV_L_NONE, RV_L_OTHER, RV_L_MOV, RV_L_CONST, RV_L_ICMP, RV_L_FCMP, RV_L_AND, RV_L_ADD, RV_L_GET };

/* The op just emitted, while no label follows it. */
typedef struct rv_last_t {
    uint32_t kind;
    uint32_t at;
    uint32_t dst;
    rv_class_t cls;
    rv_accs_t before;
    uint32_t cmp;    /* comparison index in opcode order */
    int wide;        /* comparison of 64-bit operands, or 64-bit addition */
    rv_ent_t x;
    rv_ent_t y;
} rv_last_t;

typedef struct rv_tr_t {
    rv_vm_t* vm;
    wasm_module_t* mod;
    uint64_t* code;
    uint32_t len;
    uint32_t cap;
    rv_ent_t* stk;
    uint32_t sp;
    uint32_t stk_cap;
    uint32_t max_sp;
    rv_ctl_t* ctl;
    uint32_t cp;
    uint32_t ctl_cap;
    rv_fixup_t* fix;
    uint32_t num_fix;
    uint32_t fix_cap;
    uint32_t nl;
    uint8_t* init;
    uint32_t* init_log;
    uint32_t num_init;
    uint32_t* branches; /* word and base of each branch distance */
    uint32_t num_branches;
    uint32_t branches_cap;
    uint32_t zero_lo;
    uint32_t zero_hi;
    rv_accs_t acc;
    rv_last_t last;
    int mem64;
    int failed;
} rv_tr_t;

#define RV_GROW(ptr, cap, need)                                         \
    do {                                                                \
        if ((need) > (cap)) {                                           \
            (cap) = (need) * 2u + 16u;                                  \
            (ptr) = realloc((ptr), (size_t)(cap) * sizeof(*(ptr)));     \
        }                                                               \
    } while (0)

static uint32_t rv_t(const rv_tr_t* t, uint32_t pos) {
    return t->nl + 1u + pos;
}

static void rv_w(rv_tr_t* t, uint64_t word) {
    RV_GROW(t->code, t->cap, t->len + 1u);
    t->code[t->len++] = word;
}

static uint64_t rv_pack(uint32_t w0, uint32_t w1, uint32_t hi) {
    return (uint64_t)(w0 & 0xFFFFu) | ((uint64_t)(w1 & 0xFFFFu) << 16) | ((uint64_t)hi << 32);
}

static uint64_t rv_pack4(uint32_t w0, uint32_t w1, uint32_t w2, uint32_t w3) {
    return rv_pack(w0, w1, (w2 & 0xFFFFu) | (w3 << 16));
}

static void rv_op(rv_tr_t* t, uint32_t op, uint64_t w1) {
    t->last.kind = RV_L_NONE;
    t->last.at = t->len;
    t->last.before = t->acc;
    rv_w(t, rv_word(op));
    rv_w(t, w1);
}

/* Records that the op just emitted wrote slot dst from the accumulator of class cls. */
static void rv_def(rv_tr_t* t, uint32_t dst, rv_class_t cls) {
    t->last.kind = RV_L_OTHER;
    t->last.dst = dst;
    t->last.cls = cls;
    if (t->acc.i == dst) t->acc.i = RV_NONE;
    if (t->acc.f64 == dst) t->acc.f64 = RV_NONE;
    if (t->acc.f32 == dst) t->acc.f32 = RV_NONE;
    if (!RV_ACC) return;
    if (cls == RV_C_INT) t->acc.i = dst;
    if (cls == RV_C_F64) t->acc.f64 = dst;
    if (cls == RV_C_F32) t->acc.f32 = dst;
}

static void rv_forget(rv_tr_t* t) {
    t->acc.i = t->acc.f64 = t->acc.f32 = RV_NONE;
    t->last.kind = RV_L_NONE;
}

static void rv_clobber_f(rv_tr_t* t) {
    t->acc.f64 = t->acc.f32 = RV_NONE;
}

static int rv_fits32(uint64_t v) {
    return (int64_t)v == (int64_t)(int32_t)(uint32_t)v;
}

static int rv_fits16(int64_t v) {
    return v == (int64_t)(int16_t)v;
}

/* Emits the ops that leave the value of e in slot dst. */
static void rv_put(rv_tr_t* t, const rv_ent_t* e, uint32_t dst) {
    switch (e->kind) {
        case RV_E_CONST:
            if (rv_fits32(e->imm)) {
                rv_op(t, RV_const32, rv_pack(dst, 0, (uint32_t)e->imm));
                rv_def(t, dst, RV_C_INT);
                t->last.kind = RV_L_CONST;
                return;
            } else {
                rv_op(t, RV_const64, rv_pack(dst, 0, 0));
                rv_w(t, e->imm);
            }
            break;
        case RV_E_OFFSET: {
            uint32_t op = e->is_64 ? RV_i64_add_si : RV_i32_add_si;
            if (t->last.kind == RV_L_GET && t->last.dst == e->slot && e->slot > t->nl) {
                t->acc = t->last.before;
                t->code[t->last.at] = rv_word(t->last.wide ? RV_gget64_add : RV_gget32_add);
                t->code[t->last.at + 1u] = rv_pack(dst, 0, (uint32_t)e->imm);
                rv_def(t, dst, RV_C_INT);
                return;
            }
            rv_op(t, op + (t->acc.i == e->slot), rv_pack(dst, e->slot, (uint32_t)e->imm));
            rv_def(t, dst, RV_C_INT);
            if (dst == e->slot && rv_fits16((int64_t)e->imm)) {
                t->last.kind = RV_L_ADD;
                t->last.wide = e->is_64;
                t->last.x = *e;
            }
            return;
        }
        case RV_E_SCALED:
            rv_op(t, (e->is_64 ? RV_i64_mul_si : RV_i32_mul_si) + (t->acc.i == e->index),
                  rv_pack(dst, e->index, e->scale));
            break;
        case RV_E_INDEXED: {
            uint32_t v = t->acc.i == RV_NONE ? 0u : t->acc.i == e->slot ? 1u : t->acc.i == e->index ? 2u : 0u;
            uint32_t wide = e->is_64 ? 3u : 0u;
            if (e->scale == 1 && e->imm == 0) {
                rv_op(t, (e->is_64 ? RV_i64_add_ss : RV_i32_add_ss) + v, rv_pack4(dst, e->slot, e->index, 0));
            } else if (e->imm == 0) {
                rv_op(t, RV_madd32_ss + wide + v, rv_pack4(dst, e->slot, e->index, e->scale));
            } else {
                rv_op(t, RV_maddd32_ss + wide + v, rv_pack4(dst, e->slot, e->index, e->scale));
                rv_w(t, e->imm);
            }
            break;
        }
        default:
            if (e->dirty) {
                rv_op(t, RV_wrap_s + (t->acc.i == e->slot), rv_pack(dst, e->slot, 0));
                break;
            }
            if (e->slot == dst) return;
            if (RV_FUSE && t->last.kind == RV_L_MOV) {
                t->code[t->last.at] = rv_word(RV_mov2);
                t->code[t->last.at + 1u] |= (uint64_t)(dst | (e->slot << 16)) << 32;
                rv_def(t, dst, RV_C_INT);
                t->last.kind = RV_L_NONE;
                return;
            }
            rv_op(t, RV_mov, rv_pack(dst, e->slot, 0));
            rv_def(t, dst, RV_C_INT);
            t->last.kind = RV_L_MOV;
            return;
    }
    rv_def(t, dst, RV_C_INT);
}

/* Moves the entry at stack position pos into its own slot. */
static void rv_mat(rv_tr_t* t, rv_ent_t* e, uint32_t pos) {
    uint32_t dst = rv_t(t, pos);

    rv_put(t, e, dst);
    if (e->kind > RV_E_CONST) e->bits = 0;
    e->kind = RV_E_TEMP;
    e->dirty = 0;
    e->slot = dst;
}

/* Returns a slot that holds e, which was at position pos; an i32 there may have upper bits set. */
static uint32_t rv_slot(rv_tr_t* t, rv_ent_t* e, uint32_t pos) {
    if (e->kind >= RV_E_CONST) rv_mat(t, e, pos);
    return e->slot;
}

/* As rv_slot, with the upper bits of an i32 clear. */
static uint32_t rv_clean(rv_tr_t* t, rv_ent_t* e, uint32_t pos) {
    if (e->dirty) rv_mat(t, e, pos);
    return rv_slot(t, e, pos);
}

static int rv_uses(const rv_ent_t* e, uint32_t slot) {
    if (e->kind == RV_E_CONST) return 0;
    if (e->kind == RV_E_SCALED) return e->index == slot;
    return e->slot == slot || (e->kind == RV_E_INDEXED && e->index == slot);
}

/* Must run before anything writes the slot the next push names: a pending entry may still read it. */
static void rv_guard(rv_tr_t* t) {
    if (t->sp > 0 && t->stk[t->sp - 1u].kind > RV_E_CONST && rv_uses(&t->stk[t->sp - 1u], rv_t(t, t->sp)))
        rv_mat(t, &t->stk[t->sp - 1u], t->sp - 1u);
}

static void rv_push(rv_tr_t* t, rv_ent_t e) {
    RV_GROW(t->stk, t->stk_cap, t->sp + 1u);
    t->stk[t->sp++] = e;
    if (t->sp > t->max_sp) t->max_sp = t->sp;
}

static rv_ent_t rv_pop(rv_tr_t* t) {
    return t->stk[--t->sp];
}

static rv_ent_t rv_ent(uint8_t kind, uint32_t slot, uint64_t imm) {
    rv_ent_t e;
    memset(&e, 0, sizeof(e));
    e.kind = kind;
    e.slot = slot;
    e.imm = imm;
    return e;
}

/* next is the opcode after the constant. */
static void rv_push_const(rv_tr_t* t, uint64_t bits, uint8_t next) {
    if ((next < 0x36 || next > 0x3E) && next != 0x6A && next != 0x7C) rv_guard(t);
    rv_push(t, rv_ent(RV_E_CONST, 0, bits));
}

static void rv_push_temp(rv_tr_t* t) {
    rv_push(t, rv_ent(RV_E_TEMP, rv_t(t, t->sp), 0));
}

/* Moves the entries that name locals into their own slots. */
static void rv_flush_locals(rv_tr_t* t) {
    uint32_t i;
    for (i = 0; i < t->sp; i++)
        if (t->stk[i].kind == RV_E_LOCAL || t->stk[i].kind > RV_E_CONST) rv_mat(t, &t->stk[i], i);
}

static void rv_set_local(rv_tr_t* t, uint32_t x, int tee) {
    rv_ent_t v = rv_pop(t);
    uint32_t i;

    if (!t->init[x]) {
        t->init[x] = 1;
        t->init_log[t->num_init++] = x;
    }
    if (v.kind != RV_E_LOCAL || v.slot != x || v.dirty) {
        for (i = 0; i < t->sp; i++)
            if (t->stk[i].kind != RV_E_TEMP && rv_uses(&t->stk[i], x)) rv_mat(t, &t->stk[i], i);
        if (v.kind == RV_E_TEMP && !v.dirty && t->last.kind != RV_L_NONE && t->last.dst == v.slot) {
            uint32_t kind = t->last.kind;
            uint64_t* w = &t->code[t->last.at + 1u];
            *w = (*w & ~(uint64_t)0xFFFFu) | x;
            if (t->acc.i == v.slot) t->acc.i = RV_NONE;
            if (t->acc.f64 == v.slot) t->acc.f64 = RV_NONE;
            if (t->acc.f32 == v.slot) t->acc.f32 = RV_NONE;
            rv_def(t, x, t->last.cls);
            t->last.kind = kind;
        } else {
            rv_put(t, &v, x);
        }
    }
    if (tee) {
        uint8_t bits = v.bits;
        rv_guard(t);
        rv_push(t, v.kind == RV_E_CONST ? v : rv_ent(RV_E_LOCAL, x, 0));
        t->stk[t->sp - 1u].bits = v.kind > RV_E_CONST ? 0 : bits;
    }
}

static void rv_fixup(rv_tr_t* t, uint32_t* chain, uint32_t word, uint32_t base) {
    RV_GROW(t->fix, t->fix_cap, t->num_fix + 1u);
    t->fix[t->num_fix].word = word;
    t->fix[t->num_fix].base = base;
    t->fix[t->num_fix].next = *chain;
    *chain = ++t->num_fix;
}

static void rv_set_rel(rv_tr_t* t, uint32_t word, uint32_t base, uint32_t target) {
    RV_GROW(t->branches, t->branches_cap, t->num_branches + 2u);
    t->branches[t->num_branches++] = word;
    t->branches[t->num_branches++] = base;
    t->code[word] = (t->code[word] & 0xFFFFFFFFu) | ((uint64_t)(uint32_t)((int32_t)target - (int32_t)base) << 32);
}

static void rv_bind(rv_tr_t* t, uint32_t* chain) {
    uint32_t i = *chain;
    if (!i) return;
    for (; i; i = t->fix[i - 1u].next) rv_set_rel(t, t->fix[i - 1u].word, t->fix[i - 1u].base, t->len);
    *chain = 0;
    rv_forget(t);
}

/* Points the branch op at word at to the label of c. */
static void rv_aim(rv_tr_t* t, rv_ctl_t* c, uint32_t word, uint32_t base) {
    if (c->op == 0x03)
        rv_set_rel(t, word, base, c->start);
    else
        rv_fixup(t, &c->fixups, word, base);
}

static uint32_t rv_acc_variant(const rv_tr_t* t, uint32_t acc, uint32_t x, uint32_t y) {
    (void)t;
    if (acc == RV_NONE) return 0;
    return acc == x ? 1u : acc == y ? 2u : 0u;
}

static const uint8_t rv_icmp_inverse[10] = { 1, 0, 8, 9, 6, 7, 4, 5, 2, 3 };
static const uint8_t rv_icmp_mirror[10] = { 0, 1, 4, 5, 2, 3, 8, 9, 6, 7 };

/* Emits a branch taken if c, popped from position pos, is nonzero or, if on_zero, zero; returns its word index. */
static uint32_t rv_cond(rv_tr_t* t, rv_ent_t c, uint32_t pos, int on_zero, int loop) {
    uint32_t slot;

    if (RV_FUSE && c.kind == RV_E_TEMP && t->last.dst == c.slot &&
        (t->last.kind == RV_L_ICMP || t->last.kind == RV_L_FCMP)) {
        rv_last_t cmp = t->last;
        uint32_t idx = cmp.cmp;

        t->len = cmp.at;
        t->acc = cmp.before;
        if (cmp.kind == RV_L_ICMP) {
            uint32_t base;
            if (on_zero) idx = rv_icmp_inverse[idx];
            base = (cmp.wide ? RV_b_i64_eq_ss : RV_b_i32_eq_ss) + idx * 14u + (loop ? 5u : 0u);
            if (cmp.y.kind == RV_E_CONST) {
                int64_t imm = cmp.wide ? (int64_t)cmp.y.imm : (int64_t)(int32_t)(uint32_t)cmp.y.imm;
                if (rv_fits16(imm)) {
                    rv_op(t, base + 3u + (t->acc.i == cmp.x.slot), rv_pack(cmp.x.slot, (uint32_t)imm, 0));
                    return t->len - 2u;
                }
                rv_op(t, base + (loop ? 7u : 10u) + (t->acc.i == cmp.x.slot), rv_pack(cmp.x.slot, 0, 0));
                rv_w(t, (uint64_t)imm);
                return t->len - 3u;
            }
            rv_op(t, base + rv_acc_variant(t, t->acc.i, cmp.x.slot, cmp.y.slot), rv_pack(cmp.x.slot, cmp.y.slot, 0));
        } else {
            uint32_t base = (cmp.wide ? RV_b_f64_eq_nz_ss : RV_b_f32_eq_nz_ss) + idx * 12u + (on_zero ? 6u : 0u) +
                            (loop ? 3u : 0u);
            rv_op(t, base + rv_acc_variant(t, cmp.wide ? t->acc.f64 : t->acc.f32, cmp.x.slot, cmp.y.slot),
                  rv_pack(cmp.x.slot, cmp.y.slot, 0));
        }
        return t->len - 2u;
    }
    if (RV_FUSE && c.kind == RV_E_TEMP && t->last.kind == RV_L_AND && t->last.dst == c.slot) {
        rv_last_t tst = t->last;
        t->len = tst.at;
        t->acc = tst.before;
        rv_op(t, (on_zero ? RV_b_tst_z_s : RV_b_tst_nz_s) + (loop ? 2u : 0u) + (t->acc.i == tst.x.slot),
              rv_pack(tst.x.slot, (uint32_t)tst.y.imm, 0));
        return t->len - 2u;
    }
    slot = rv_slot(t, &c, pos);
    rv_op(t, (on_zero ? RV_br_z_s : RV_br_nz_s) + (loop ? 2u : 0u) + (t->acc.i == slot), rv_pack(slot, 0, 0));
    return t->len - 2u;
}

static void rv_return(rv_tr_t* t) {
    const rv_ctl_t* c = &t->ctl[0];
    uint32_t n = c->results;
    uint32_t i;

    if (n == 0) {
        rv_op(t, RV_ret0, rv_pack(0, t->nl, 0));
    } else if (n == 1) {
        rv_ent_t e = t->stk[t->sp - 1u];
        wasm_valtype_t type = wasm__module_functype(t->mod, t->mod->funcs[c->start].type_idx)->results[0];
        uint32_t slot = rv_clean(t, &e, t->sp - 1u);
        uint32_t op = type == WASM_TYPE_F64   ? RV_ret_f64
                      : type == WASM_TYPE_F32 ? RV_ret_f32
                      : t->acc.i == slot      ? RV_ret_a
                                              : RV_ret_s;
        rv_op(t, op, rv_pack(slot, t->nl, 0));
    } else {
        for (i = t->sp - n; i < t->sp; i++) {
            rv_ent_t e = t->stk[i];
            rv_mat(t, &e, i);
        }
        rv_op(t, RV_retn, rv_pack(rv_t(t, t->sp - n), t->nl, n));
    }
}

static uint32_t rv_arity(const rv_ctl_t* c) {
    return c->op == 0x03 ? c->params : c->results;
}

/* Returns whether a branch to c leaves the top entries where they are. */
static int rv_in_place(const rv_tr_t* t, const rv_ctl_t* c) {
    uint32_t n = rv_arity(c);
    uint32_t i;
    for (i = 0; i < n; i++) {
        const rv_ent_t* e = &t->stk[t->sp - n + i];
        if (e->kind != RV_E_TEMP || e->dirty || e->slot != rv_t(t, c->height + i)) return 0;
    }
    return 1;
}

/* Emits a jump to the label of c, fused with the op before it where one exists. */
static void rv_goto(rv_tr_t* t, rv_ctl_t* c) {
    rv_last_t last = t->last;
    int loop = c->op == 0x03;
    int64_t imm;

    if (RV_FUSE && loop && last.kind == RV_L_ADD) {
        t->len = last.at;
        rv_op(t, last.wide ? RV_add64_brl : RV_add32_brl, rv_pack(last.x.slot, (uint32_t)last.x.imm, 0));
    } else if (RV_FUSE && !loop && last.kind == RV_L_MOV) {
        uint64_t w = t->code[last.at + 1u];
        t->len = last.at;
        rv_op(t, RV_mov_br, w);
    } else if (RV_FUSE && !loop && last.kind == RV_L_CONST &&
               (imm = (int64_t)t->code[last.at + 1u] >> 32, rv_fits16(imm))) {
        t->len = last.at;
        rv_op(t, RV_const_br, rv_pack(last.dst, (uint32_t)imm, 0));
    } else {
        rv_op(t, loop ? RV_brl : RV_br, 0);
    }
    rv_aim(t, c, t->len - 1u, t->len - 2u);
}

static void rv_jump(rv_tr_t* t, uint32_t depth) {
    rv_ctl_t* c = &t->ctl[t->cp - 1u - depth];
    uint32_t n = rv_arity(c);
    uint32_t i;

    if (c->op == 0) {
        rv_return(t);
        return;
    }
    for (i = 0; i < n; i++) rv_put(t, &t->stk[t->sp - n + i], rv_t(t, c->height + i));
    rv_goto(t, c);
}

static void rv_br_if(rv_tr_t* t, uint32_t depth) {
    rv_ctl_t* c = &t->ctl[t->cp - 1u - depth];
    rv_ent_t cond = rv_pop(t);
    uint32_t skip = 0;
    uint32_t at;

    if (c->op != 0 && rv_in_place(t, c)) {
        at = rv_cond(t, cond, t->sp, 0, c->op == 0x03);
        rv_aim(t, c, at + 1u, at);
        return;
    }
    at = rv_cond(t, cond, t->sp, 1, 0);
    rv_fixup(t, &skip, at + 1u, at);
    rv_jump(t, depth);
    rv_bind(t, &skip);
}

static int rv_br_table(rv_tr_t* t, wasm__reader_t* r) {
    uint32_t count = wasm__read_leb128_u32(r);
    rv_ent_t index = rv_pop(t);
    uint32_t slot = rv_slot(t, &index, t->sp);
    uint32_t at = t->len;
    uint32_t* depths = (uint32_t*)malloc(((size_t)count + 1u) * sizeof(uint32_t));
    uint32_t i;

    rv_op(t, RV_br_table_s + (t->acc.i == slot), rv_pack(slot, 0, count));
    for (i = 0; i <= count; i++) {
        depths[i] = wasm__read_leb128_u32(r);
        rv_w(t, 0);
    }
    for (i = 0; i <= count; i++) {
        rv_ctl_t* c = &t->ctl[t->cp - 1u - depths[i]];
        if (c->op != 0 && rv_in_place(t, c)) {
            rv_aim(t, c, at + 2u + i, at);
            continue;
        }
        rv_forget(t);
        rv_set_rel(t, at + 2u + i, at, t->len);
        rv_jump(t, depths[i]);
    }
    free(depths);
    return 1;
}

static uint32_t rv_int_bin_base(uint8_t op) {
#define RV_CMP_BASE(first, p) return p + (uint32_t)(op - first) * 6u
    if (op >= 0x46 && op <= 0x4F) RV_CMP_BASE(0x46, RV_i32_eq_ss);
    if (op >= 0x51 && op <= 0x5A) RV_CMP_BASE(0x51, RV_i64_eq_ss);
    if (op >= 0x6A && op <= 0x78) RV_CMP_BASE(0x6A, RV_i32_add_ss);
    RV_CMP_BASE(0x7C, RV_i64_add_ss);
#undef RV_CMP_BASE
}

static void rv_int_bin(rv_tr_t* t, uint8_t op) {
    rv_ent_t y = rv_pop(t);
    rv_ent_t x = rv_pop(t);
    uint32_t pos = t->sp;
    uint32_t pos_x = pos;
    uint32_t pos_y = pos + 1u;
    int is_cmp = op <= 0x5A;
    int wide = (op >= 0x51 && op <= 0x5A) || op >= 0x7C;
    uint32_t rel = is_cmp ? op - (wide ? 0x51u : 0x46u) : op - (wide ? 0x7Cu : 0x6Au);
    int commutes = is_cmp ? 0 : rel == 0 || rel == 2 || (rel >= 7 && rel <= 9);
    uint32_t base, slot_x, slot_y;
    uint32_t dst = rv_t(t, pos);

    if (x.kind == RV_E_CONST && y.kind == RV_E_CONST) rv_mat(t, &x, pos);
    if (x.kind == RV_E_CONST && (commutes || is_cmp)) {
        rv_ent_t swap = x;
        x = y;
        y = swap;
        if (is_cmp) {
            rel = rv_icmp_mirror[rel];
            op = (uint8_t)((wide ? 0x51u : 0x46u) + rel);
        }
        pos_x = pos + 1u;
        pos_y = pos;
    }
    if (y.kind == RV_E_CONST && !wide) y.imm = (uint64_t)(int64_t)(int32_t)(uint32_t)y.imm;
    if (RV_FUSE && !wide && rel == 7 && !is_cmp && y.kind == RV_E_CONST && x.bits > 0 && x.kind <= RV_E_LOCAL &&
        !x.dirty && (~y.imm & ((UINT64_C(1) << x.bits) - 1u)) == 0 && x.slot != rv_t(t, pos + 1u)) {
        rv_push(t, x);
        return;
    }
    if (RV_FUSE && !is_cmp && (rel == 2 || rel == 10) && y.kind == RV_E_CONST && x.kind <= RV_E_LOCAL) {
        uint64_t scale = rel == 2 ? y.imm : (y.imm & (wide ? 63u : 31u)) < 16u ? UINT64_C(1) << (y.imm & 15u) : 0u;
        if (scale > 0 && scale <= 0xFFFFu) {
            rv_ent_t e = rv_ent(RV_E_SCALED, 0, 0);
            e.index = x.slot;
            e.scale = (uint16_t)scale;
            e.is_64 = (uint8_t)wide;
            rv_push(t, e);
            return;
        }
    }
    if (RV_FUSE && !is_cmp && rel == 0 && y.kind != RV_E_CONST) {
        rv_ent_t b = x, s = y;
        uint32_t pos_b = pos_x, pos_s = pos_y;
        int scaled;
        if (b.kind == RV_E_SCALED && s.kind != RV_E_SCALED) {
            b = y, s = x;
            pos_b = pos_y, pos_s = pos_x;
        }
        scaled = s.kind == RV_E_SCALED && s.is_64 == wide;
        if (scaled || wide == t->mem64) {
            if (b.kind == RV_E_SCALED || b.kind == RV_E_INDEXED || (b.kind == RV_E_OFFSET && b.is_64 != wide))
                rv_mat(t, &b, pos_b);
            if (!scaled) {
                rv_slot(t, &s, pos_s);
                s.index = s.slot;
                s.scale = 1;
            }
            s.imm = b.kind == RV_E_OFFSET ? b.imm : 0;
            s.kind = RV_E_INDEXED;
            s.slot = b.slot;
            s.is_64 = (uint8_t)wide;
            s.dirty = 0;
            s.bits = 0;
            rv_push(t, s);
            return;
        }
    }
    if (RV_FUSE && !is_cmp && rel <= 1 && y.kind == RV_E_CONST) {
        uint64_t imm = rel == 1 ? 0u - y.imm : y.imm;
        if ((x.kind == RV_E_OFFSET || x.kind == RV_E_INDEXED) && x.is_64 == wide && rv_fits32(x.imm + imm) &&
            rv_fits32(imm)) {
            x.imm += imm;
            rv_push(t, x);
            return;
        }
        if (x.kind == RV_E_SCALED) rv_mat(t, &x, pos_x);
        if (x.kind <= RV_E_LOCAL && rv_fits32(imm)) {
            x.kind = RV_E_OFFSET;
            x.bits = 0;
            x.imm = imm;
            x.is_64 = (uint8_t)wide;
            x.dirty = 0;
            rv_push(t, x);
            return;
        }
    }
    base = rv_int_bin_base(op);
    if (y.kind == RV_E_CONST && rv_fits32(y.imm)) {
        slot_x = rv_slot(t, &x, pos_x);
        rv_op(t, base + 3u + (t->acc.i == slot_x), rv_pack(dst, slot_x, (uint32_t)y.imm));
    } else if (x.kind == RV_E_CONST && rv_fits32(wide ? x.imm : (uint64_t)(int64_t)(int32_t)(uint32_t)x.imm)) {
        slot_y = rv_slot(t, &y, pos_y);
        rv_op(t, base + 5u, rv_pack(dst, slot_y, (uint32_t)x.imm));
    } else {
        rv_slot(t, &x, pos_x);
        rv_slot(t, &y, pos_y);
        rv_op(t, base + rv_acc_variant(t, t->acc.i, x.slot, y.slot), rv_pack4(dst, x.slot, y.slot, 0));
    }
    rv_def(t, dst, RV_C_INT);
    if (is_cmp) {
        t->last.kind = RV_L_ICMP;
        t->last.cmp = rel;
        t->last.wide = wide;
        t->last.x = x;
        t->last.y = y;
    }
    rv_push_temp(t);
    if (is_cmp) t->stk[t->sp - 1u].bits = 1;
    if (!is_cmp && !wide && rel == 7 && y.kind == RV_E_CONST) {
        uint32_t mask = (uint32_t)y.imm;
        if ((mask & (mask + 1u)) == 0 && mask < 0xFFFFFFu) t->stk[t->sp - 1u].bits = (uint8_t)wasm__popcnt32(mask);
        if (mask <= 0xFFFFu) {
            t->last.kind = RV_L_AND;
            t->last.x = x;
            t->last.y = y;
        }
    }
}

static void rv_eqz(rv_tr_t* t, int wide) {
    rv_ent_t* e = &t->stk[t->sp - 1u];

    if (RV_FUSE && !wide && e->kind == RV_E_TEMP && t->last.kind == RV_L_ICMP && t->last.dst == e->slot) {
        uint32_t from = t->last.cmp;
        uint32_t to = rv_icmp_inverse[from];
        uint32_t first = t->last.wide ? RV_i64_eq_ss : RV_i32_eq_ss;
        uint32_t v;
        for (v = 0; v < 6u; v++) {
            if (t->code[t->last.at] != rv_word(first + from * 6u + v)) continue;
            t->code[t->last.at] = rv_word(first + to * 6u + v);
            t->last.cmp = to;
            return;
        }
    }
    rv_push(t, rv_ent(RV_E_CONST, 0, 0));
    rv_int_bin(t, wide ? 0x51 : 0x46);
}

static void rv_flt_bin(rv_tr_t* t, uint32_t base, rv_class_t cls, int is_cmp, uint32_t cmp) {
    rv_ent_t y = rv_pop(t);
    rv_ent_t x = rv_pop(t);
    uint32_t pos = t->sp;
    uint32_t dst = rv_t(t, pos);
    const rv_ent_t* imm = NULL;
    uint32_t acc;

    if (x.kind == RV_E_CONST && y.kind == RV_E_CONST) rv_mat(t, &x, pos);
    if (RV_FUSE && y.kind == RV_E_CONST) {
        imm = &y;
    } else if (RV_FUSE && x.kind == RV_E_CONST) {
        imm = &x;
    } else {
        rv_slot(t, &x, pos);
        rv_slot(t, &y, pos + 1u);
    }
    acc = cls == RV_C_F64 ? t->acc.f64 : t->acc.f32;
    if (imm) {
        const rv_ent_t* e = imm == &y ? &x : &y;
        uint32_t v = imm == &x ? 5u : acc == e->slot ? 4u : 3u;
        rv_op(t, base + v, rv_pack(dst, e->slot, cls == RV_C_F32 ? (uint32_t)imm->imm : 0u));
        if (cls == RV_C_F64) rv_w(t, imm->imm);
    } else {
        rv_op(t, base + rv_acc_variant(t, acc, x.slot, y.slot), rv_pack4(dst, x.slot, y.slot, 0));
    }
    rv_def(t, dst, is_cmp ? RV_C_INT : cls);
    if (is_cmp && !imm) {
        t->last.kind = RV_L_FCMP;
        t->last.cmp = cmp;
        t->last.wide = cls == RV_C_F64;
        t->last.x = x;
        t->last.y = y;
    }
    rv_push_temp(t);
}

static void rv_un(rv_tr_t* t, uint32_t op, rv_class_t from, rv_class_t to) {
    rv_ent_t x = rv_pop(t);
    uint32_t slot = rv_slot(t, &x, t->sp);
    uint32_t acc = from == RV_C_INT ? t->acc.i : from == RV_C_F64 ? t->acc.f64 : t->acc.f32;

    rv_op(t, op + (acc == slot), rv_pack(rv_t(t, t->sp), slot, 0));
    rv_def(t, rv_t(t, t->sp), to);
    rv_push_temp(t);
}

/* Picks the address mode for a width-byte access at *e + offset; *hi receives the upper half of the op's word. */
static uint32_t rv_address(rv_tr_t* t, rv_ent_t* e, uint32_t pos, uint64_t offset, uint32_t width, uint32_t* hi) {
    uint64_t size = t->vm->mem_size;

    if (RV_FUSE && e->kind == RV_E_CONST) {
        uint64_t base = t->mem64 ? e->imm : (uint32_t)e->imm;
        if (base <= UINT32_MAX && offset <= UINT32_MAX && base + offset <= UINT32_MAX && base + offset + width <= size) {
            *hi = (uint32_t)(base + offset);
            e->slot = 0;
            return 9;
        }
    }
    if (RV_FUSE && e->kind == RV_E_OFFSET && offset == 0 && e->is_64 == t->mem64 && size >= width) {
        *hi = (uint32_t)e->imm;
        return (t->mem64 ? 6u : 4u) + (t->acc.i == e->slot);
    }
    rv_slot(t, e, pos);
    *hi = (uint32_t)offset;
    if (!t->mem64) return t->acc.i == e->slot;
    if (offset + width <= size && offset <= UINT32_MAX) return 2u + (t->acc.i == e->slot);
    return 8;
}

static int rv_indexable(const rv_tr_t* t, const rv_ent_t* e, uint64_t offset, uint32_t width) {
    return e->kind == RV_E_INDEXED && e->is_64 == t->mem64 && offset <= UINT32_MAX &&
           offset + width <= t->vm->mem_size;
}

static int rv_load(rv_tr_t* t, uint8_t op, uint64_t offset) {
    static const uint8_t kinds[14] = { 0, 1, 2, 3, 4, 5, 6, 7, 8, 5, 9, 7, 10, 0 };
    static const uint8_t widths[14] = { 4, 8, 4, 8, 1, 1, 2, 2, 1, 1, 2, 2, 4, 4 };
    uint32_t i = op - 0x28u;
    rv_ent_t e = rv_pop(t);
    uint32_t hi;
    uint32_t mode;

    if (!t->mem64 && offset > UINT32_MAX) return 0;
    if (rv_indexable(t, &e, offset, widths[i])) {
        uint32_t v = rv_acc_variant(t, t->acc.i, e.slot, e.index);
        rv_op(t, RV_ld_u32_x32_ss + kinds[i] * 6u + (t->mem64 ? 3u : 0u) + v,
              rv_pack4(rv_t(t, t->sp), e.slot, e.index, e.scale));
        rv_w(t, (uint32_t)e.imm | (offset << 32));
        rv_def(t, rv_t(t, t->sp), op == 0x2A ? RV_C_F32 : op == 0x2B ? RV_C_F64 : RV_C_INT);
        rv_push_temp(t);
        t->stk[t->sp - 1u].bits = kinds[i] == 5 ? 8 : kinds[i] == 7 ? 16 : 0;
        return 1;
    }
    mode = rv_address(t, &e, t->sp, offset, widths[i], &hi);
    rv_op(t, RV_ld_u32_m32_s + kinds[i] * 10u + mode, rv_pack(rv_t(t, t->sp), e.slot, hi));
    if (mode == 8) rv_w(t, offset);
    rv_def(t, rv_t(t, t->sp), op == 0x2A ? RV_C_F32 : op == 0x2B ? RV_C_F64 : RV_C_INT);
    rv_push_temp(t);
    t->stk[t->sp - 1u].bits = kinds[i] == 5 ? 8 : kinds[i] == 7 ? 16 : 0;
    return 1;
}

static int rv_store(rv_tr_t* t, uint8_t op, uint64_t offset) {
    static const uint8_t kinds[9] = { 2, 3, 2, 3, 0, 1, 0, 1, 2 };
    static const uint8_t widths[9] = { 4, 8, 4, 8, 1, 2, 1, 2, 4 };
    uint32_t i = op - 0x36u;
    rv_ent_t v = rv_pop(t);
    rv_ent_t e = rv_pop(t);
    uint32_t hi, mode, val, w1 = 0;
    int64_t imm = 0;
    int is_imm = 0;

    if (!t->mem64 && offset > UINT32_MAX) return 0;
    if (v.kind == RV_E_CONST) {
        imm = widths[i] == 4 ? (int64_t)(int32_t)(uint32_t)v.imm : (int64_t)v.imm;
        is_imm = RV_FUSE && rv_fits16(imm);
    }
    if (!is_imm) {
        if (v.kind >= RV_E_CONST && e.kind > RV_E_CONST && rv_uses(&e, rv_t(t, t->sp + 1u))) rv_mat(t, &e, t->sp);
        rv_slot(t, &v, t->sp + 1u);
    }
    if (rv_indexable(t, &e, offset, widths[i])) {
        uint32_t x = rv_acc_variant(t, t->acc.i, e.slot, e.index);
        val = is_imm ? 2u : t->acc.i == v.slot ? 1u : 0u;
        if (val == 1u) x = 0;
        rv_op(t, RV_st_8_x32_ss_s + kinds[i] * 18u + (t->mem64 ? 9u : 0u) + x * 3u + val,
              rv_pack4(is_imm ? (uint32_t)imm : v.slot, e.slot, e.index, e.scale));
        rv_w(t, (uint32_t)e.imm | (offset << 32));
        return 1;
    }
    mode = rv_address(t, &e, t->sp, offset, widths[i], &hi);
    if (op == 0x39 && !is_imm && t->acc.f64 == v.slot) {
        rv_op(t, RV_st_f64_m32_s + mode, rv_pack(e.slot, 0, hi));
    } else if (op == 0x38 && !is_imm && t->acc.f32 == v.slot) {
        rv_op(t, RV_st_f32_m32_s + mode, rv_pack(e.slot, 0, hi));
    } else {
        val = is_imm ? 2u : t->acc.i == v.slot ? 1u : 0u;
        w1 = is_imm ? (uint32_t)imm : v.slot;
        rv_op(t, RV_st_8_m32_s_s + kinds[i] * 30u + mode * 3u + val, rv_pack(e.slot, w1, hi));
    }
    if (mode == 8) rv_w(t, offset);
    return 1;
}

static int rv_copy_size(uint64_t n) {
    static const uint8_t sizes[7] = { 8, 16, 24, 32, 40, 48, 64 };
    int i;
    for (i = 0; i < 7; i++)
        if (sizes[i] == n) return i;
    return -1;
}

static void rv_bulk(rv_tr_t* t, int is_fill) {
    rv_ent_t len = rv_pop(t);
    rv_ent_t b = rv_pop(t);
    rv_ent_t d = rv_pop(t);
    uint32_t pos = t->sp;
    int size = RV_INLINE_COPY && len.kind == RV_E_CONST && len.imm <= t->vm->mem_size ? rv_copy_size(len.imm) : -1;

    if (size >= 0 && is_fill && b.kind == RV_E_CONST && (b.imm & 0xFFu) == 0) {
        rv_slot(t, &d, pos);
        rv_op(t, (t->mem64 ? RV_zero64_8 : RV_zero32_8) + (uint32_t)size, rv_pack(d.slot, 0, 0));
        return;
    }
    rv_slot(t, &d, pos);
    rv_slot(t, &b, pos + 1u);
    if (size >= 0 && !is_fill) {
        rv_op(t, (t->mem64 ? RV_cpy64_8 : RV_cpy32_8) + (uint32_t)size, rv_pack(d.slot, b.slot, 0));
        return;
    }
    rv_slot(t, &len, pos + 2u);
    rv_op(t, is_fill ? RV_fill : RV_cpy, rv_pack4(d.slot, b.slot, len.slot, 0));
    rv_clobber_f(t);
}

static int rv_call(rv_tr_t* t, uint32_t op, uint32_t type_idx, uint32_t extra, uint64_t target, int tail) {
    const wasm_functype_t* ft = wasm__module_functype(t->mod, type_idx);
    uint32_t base = t->sp - ft->num_params;
    uint32_t i;

    for (i = base; i < t->sp; i++) rv_mat(t, &t->stk[i], i);
    if (tail && op == RV_call) {
        rv_op(t, RV_ret_call, rv_pack(rv_t(t, base), t->nl, ft->num_params));
        rv_w(t, target);
        return 1;
    }
    rv_op(t, op, rv_pack(rv_t(t, base), extra, type_idx));
    rv_w(t, target);
    rv_forget(t);
    t->sp = base;
    for (i = 0; i < ft->num_results; i++) {
        if (ft->results[i] == WASM_TYPE_V128) return 0;
        rv_push_temp(t);
    }
    if (ft->num_results == 1 && RV_ACC) {
        if (ft->results[0] == WASM_TYPE_F64)
            t->acc.f64 = op == RV_call ? rv_t(t, base) : RV_NONE;
        else if (ft->results[0] == WASM_TYPE_F32)
            t->acc.f32 = op == RV_call ? rv_t(t, base) : RV_NONE;
        else
            t->acc.i = rv_t(t, base);
    }
    if (tail) rv_return(t);
    return 1;
}

static void rv_open_block(rv_tr_t* t, uint8_t op, uint32_t params, uint32_t results) {
    rv_ctl_t* c;

    RV_GROW(t->ctl, t->ctl_cap, t->cp + 1u);
    c = &t->ctl[t->cp++];
    memset(c, 0, sizeof(*c));
    c->op = op;
    c->height = t->sp - params;
    c->params = params;
    c->results = results;
    c->start = t->len;
    c->init_mark = t->num_init;
}

static void rv_reset_stack(rv_tr_t* t, const rv_ctl_t* c, uint32_t count) {
    t->sp = c->height;
    while (count-- > 0) rv_push_temp(t);
    while (t->num_init > c->init_mark) t->init[t->init_log[--t->num_init]] = 0;
}

static void rv_settle(rv_tr_t* t, uint32_t n) {
    uint32_t i;
    for (i = t->sp - n; i < t->sp; i++) rv_mat(t, &t->stk[i], i);
}

/* Skips code that cannot run, up to the else or end that closes the innermost block. */
static void rv_skip_dead(wasm__reader_t* r) {
    uint32_t depth = 0;
    while (r->ptr < r->end) {
        uint8_t op = *r->ptr;
        if (depth == 0 && (op == 0x05 || op == 0x0B)) return;
        r->ptr++;
        if (op == 0x02 || op == 0x03 || op == 0x04 || op == 0x06 || op == 0x1F) depth++;
        if (op == 0x0B || op == 0x18) depth--;
        wasm__skip_immediates(op, r);
    }
}

static uint32_t rv_un_op(uint8_t op, rv_class_t* from, rv_class_t* to) {
    *from = *to = RV_C_INT;
    switch (op) {
        case 0x67: return RV_i32_clz_s;
        case 0x68: return RV_i32_ctz_s;
        case 0x69: return RV_i32_popcnt_s;
        case 0x79: return RV_i64_clz_s;
        case 0x7A: return RV_i64_ctz_s;
        case 0x7B: return RV_i64_popcnt_s;
        case 0xAC:
        case 0xC4: return RV_i64_ext32_s;
        case 0xC0: return RV_i32_ext8_s;
        case 0xC1: return RV_i32_ext16_s;
        case 0xC2: return RV_i64_ext8_s;
        case 0xC3: return RV_i64_ext16_s;
        default: break;
    }
    if (op >= 0x8B && op <= 0x91) {
        *from = *to = RV_C_F32;
        return RV_f32_abs_s + (op - 0x8Bu) * 2u;
    }
    if (op >= 0x99 && op <= 0x9F) {
        *from = *to = RV_C_F64;
        return RV_f64_abs_s + (op - 0x99u) * 2u;
    }
    if (op >= 0xA8 && op <= 0xAB) {
        *from = op <= 0xA9 ? RV_C_F32 : RV_C_F64;
        return RV_i32_trunc_f32_s_s + (op - 0xA8u) * 2u;
    }
    if (op >= 0xAE && op <= 0xB1) {
        *from = op <= 0xAF ? RV_C_F32 : RV_C_F64;
        return RV_i64_trunc_f32_s_s + (op - 0xAEu) * 2u;
    }
    if (op >= 0xB2 && op <= 0xB6) {
        *from = op == 0xB6 ? RV_C_F64 : RV_C_INT;
        *to = RV_C_F32;
        return RV_f32_conv_i32_s_s + (op - 0xB2u) * 2u;
    }
    *from = op == 0xBB ? RV_C_F32 : RV_C_INT;
    *to = RV_C_F64;
    return RV_f64_conv_i32_s_s + (op - 0xB7u) * 2u;
}

/* Translates the body of function fi; returns 0 if it uses something unsupported. */
static int rv_body(rv_tr_t* t, uint32_t fi) {
    wasm_module_t* mod = t->mod;
    const wasm_func_t* func = &mod->funcs[fi];
    const wasm_functype_t* ft = wasm__module_functype(mod, func->type_idx);
    wasm__reader_t r;
    uint32_t i;

    for (i = 0; i < func->num_locals; i++)
        if (func->locals[i] == WASM_TYPE_V128) return 0;
    for (i = 0; i < ft->num_results; i++)
        if (ft->results[i] == WASM_TYPE_V128) return 0;
    t->nl = func->num_locals > ft->num_results ? func->num_locals : ft->num_results;
    t->init = (uint8_t*)calloc(t->nl + 1u, 1);
    t->init_log = (uint32_t*)malloc((t->nl + 1u) * sizeof(uint32_t));
    memset(t->init, 1, ft->num_params);
    t->zero_lo = RV_NONE;
    rv_forget(t);
    rv_open_block(t, 0, 0, ft->num_results);
    t->ctl[0].start = fi;
    r.ptr = func->code;
    r.end = func->code + func->code_len;
    r.malformed = 0;
    while (r.ptr < r.end) {
        uint8_t op = *r.ptr++;
        int dead = 0;

        switch (op) {
            case 0x00:
                rv_op(t, RV_unreachable, 0);
                dead = 1;
                break;
            case 0x01:
                break;
            case 0x02:
            case 0x03:
            case 0x04: {
                wasm__blocktype_t bt;
                rv_ent_t cond = { 0 };
                uint32_t at;

                if (wasm__read_blocktype(mod, &r, &bt) != WASM_OK) return 0;
                if (op == 0x04) cond = rv_pop(t);
                for (i = 0; i < t->sp; i++)
                    if (t->stk[i].kind == RV_E_LOCAL || t->stk[i].kind > RV_E_CONST) break;
                if (i < t->sp || bt.param_arity > 0) {
                    if (op == 0x04 && cond.kind != RV_E_TEMP) rv_mat(t, &cond, t->sp);
                    rv_flush_locals(t);
                    rv_settle(t, bt.param_arity);
                    if (t->last.kind != RV_L_NONE) t->last.kind = RV_L_OTHER;
                }
                if (RV_FUSE && op == 0x04 && *r.ptr == 0x0C && bt.param_arity == 0) {
                    wasm__reader_t next = r;
                    uint32_t depth;

                    next.ptr++;
                    depth = wasm__read_leb128_u32(&next);
                    if (*next.ptr == 0x05 || *next.ptr == 0x0B) {
                        rv_open_block(t, 0x02, 0, bt.result_arity);
                        rv_push(t, cond);
                        rv_br_if(t, depth);
                        r.ptr = next.ptr + (*next.ptr == 0x05);
                        break;
                    }
                }
                if (op == 0x04) {
                    at = rv_cond(t, cond, t->sp, 1, 0);
                    rv_open_block(t, op, bt.param_arity, bt.result_arity);
                    rv_fixup(t, &t->ctl[t->cp - 1u].if_fixup, at + 1u, at);
                } else {
                    if (op == 0x03) rv_forget(t);
                    rv_open_block(t, op, bt.param_arity, bt.result_arity);
                }
                break;
            }
            case 0x05: {
                rv_ctl_t* c = &t->ctl[t->cp - 1u];
                rv_settle(t, c->results);
                rv_goto(t, c);
                rv_bind(t, &c->if_fixup);
                rv_reset_stack(t, c, c->params);
                break;
            }
            case 0x0B: {
                rv_ctl_t* c = &t->ctl[t->cp - 1u];
                if (c->op == 0) {
                    rv_return(t);
                    return !t->failed;
                }
                rv_settle(t, c->results);
                rv_bind(t, &c->if_fixup);
                rv_bind(t, &c->fixups);
                rv_reset_stack(t, c, c->results);
                t->cp--;
                break;
            }
            case 0x0C:
                rv_jump(t, wasm__read_leb128_u32(&r));
                dead = 1;
                break;
            case 0x0D:
                rv_br_if(t, wasm__read_leb128_u32(&r));
                break;
            case 0x0E:
                rv_br_table(t, &r);
                dead = 1;
                break;
            case 0x0F:
                rv_return(t);
                dead = 1;
                break;
            case 0x10:
            case 0x12: {
                uint32_t callee = wasm__read_leb128_u32(&r);
                const wasm_func_t* f = &mod->funcs[callee];
                uint64_t target = f->is_import ? (uint64_t)(uintptr_t)f : (uint64_t)(uintptr_t)&t->vm->funcs[callee];
                if (!rv_call(t, f->is_import ? RV_call_host : RV_call, f->type_idx, 0, target, op == 0x12)) return 0;
                dead = op == 0x12;
                break;
            }
            case 0x11: {
                uint32_t type_idx = wasm__read_leb128_u32(&r);
                wasm_table_t* table = wasm__table_at(mod, wasm__read_leb128_u32(&r));
                rv_ent_t index = rv_pop(t);
                uint32_t pos = t->sp;
                uint32_t n = wasm__module_functype(mod, type_idx)->num_params;
                uint32_t slot = index.kind == RV_E_LOCAL ? index.slot : rv_slot(t, &index, pos);

                (void)n;
                if (!rv_call(t, RV_call_ind, type_idx, slot, (uint64_t)(uintptr_t)table, 0)) return 0;
                break;
            }
            case 0x1A:
                rv_pop(t);
                break;
            case 0x1C:
            case 0x1B: {
                rv_ent_t c, y, x;
                uint32_t pos;

                if (op == 0x1C) wasm__skip_immediates(op, &r);
                c = rv_pop(t);
                y = rv_pop(t);
                x = rv_pop(t);
                pos = t->sp;
                rv_clean(t, &x, pos);
                rv_clean(t, &y, pos + 1u);
                rv_slot(t, &c, pos + 2u);
                rv_op(t, RV_select_s + (t->acc.i == c.slot), rv_pack4(rv_t(t, pos), x.slot, y.slot, c.slot));
                rv_def(t, rv_t(t, pos), RV_C_INT);
                rv_push_temp(t);
                break;
            }
            case 0x20: {
                uint32_t x = wasm__read_leb128_u32(&r);
                if (!t->init[x]) {
                    if (t->zero_lo == RV_NONE || x < t->zero_lo) t->zero_lo = x;
                    if (x + 1u > t->zero_hi) t->zero_hi = x + 1u;
                }
                if (*r.ptr < 0x36 || *r.ptr > 0x3E) rv_guard(t);
                rv_push(t, rv_ent(RV_E_LOCAL, x, 0));
                break;
            }
            case 0x21:
            case 0x22:
                rv_set_local(t, wasm__read_leb128_u32(&r), op == 0x22);
                break;
            case 0x23:
            case 0x24: {
                wasm_global_t* g = &mod->globals[wasm__read_leb128_u32(&r)];
                wasm_value_t* cell = g->is_import ? g->import_value : &g->value;
                int wide = g->type == WASM_TYPE_I64 || g->type == WASM_TYPE_F64;

                if (!wide && g->type != WASM_TYPE_I32 && g->type != WASM_TYPE_F32) return 0;
                if (op == 0x23) {
                    rv_guard(t);
                    rv_op(t, wide ? RV_gget64 : RV_gget32, rv_pack(rv_t(t, t->sp), 0, 0));
                    rv_w(t, (uint64_t)(uintptr_t)&cell->of);
                    rv_def(t, rv_t(t, t->sp), RV_C_INT);
                    if (RV_FUSE && (g->type == WASM_TYPE_I32 || g->type == WASM_TYPE_I64)) {
                        t->last.kind = RV_L_GET;
                        t->last.wide = wide;
                    }
                    rv_push_temp(t);
                } else {
                    rv_ent_t v = rv_pop(t);
                    uint32_t slot = rv_slot(t, &v, t->sp);
                    uint32_t set = t->acc.i == slot ? (wide ? RV_gset64_a : RV_gset32_a)
                                                    : (wide ? RV_gset64_s : RV_gset32_s);
                    rv_op(t, set, rv_pack(slot, 0, 0));
                    rv_w(t, (uint64_t)(uintptr_t)&cell->of);
                }
                break;
            }
            case 0x3F:
                if (*r.ptr++ != 0) return 0;
                rv_guard(t);
                rv_op(t, RV_mem_size, rv_pack(rv_t(t, t->sp), 0, 0));
                rv_def(t, rv_t(t, t->sp), RV_C_INT);
                rv_push_temp(t);
                break;
            case 0x40: {
                rv_ent_t n = rv_pop(t);
                if (*r.ptr++ != 0) return 0;
                rv_slot(t, &n, t->sp);
                rv_op(t, RV_mem_grow, rv_pack(rv_t(t, t->sp), n.slot, 0));
                rv_clobber_f(t);
                rv_def(t, rv_t(t, t->sp), RV_C_INT);
                rv_push_temp(t);
                break;
            }
            case 0x41:
                rv_push_const(t, (uint32_t)wasm__read_leb128_i32(&r), *r.ptr);
                break;
            case 0x42:
                rv_push_const(t, (uint64_t)wasm__read_leb128_i64(&r), *r.ptr);
                break;
            case 0x43:
                rv_push_const(t, wasm__load_le32(r.ptr), r.ptr[4]);
                r.ptr += 4;
                break;
            case 0x44:
                rv_push_const(t, wasm__load_le64(r.ptr), r.ptr[8]);
                r.ptr += 8;
                break;
            case 0x45:
                rv_eqz(t, 0);
                break;
            case 0x50:
                rv_eqz(t, 1);
                break;
            case 0xA7: {
                rv_ent_t* e = &t->stk[t->sp - 1u];
                if (e->kind > RV_E_CONST) rv_mat(t, e, t->sp - 1u);
                if (e->kind == RV_E_CONST)
                    e->imm = (uint32_t)e->imm;
                else if (e->bits == 0)
                    e->dirty = 1;
                break;
            }
            case 0xAD: {
                rv_ent_t* e = &t->stk[t->sp - 1u];
                if (e->dirty || e->kind > RV_E_CONST) rv_mat(t, e, t->sp - 1u);
                break;
            }
            case 0xBC:
            case 0xBD:
            case 0xBE:
            case 0xBF: {
                rv_ent_t* e = &t->stk[t->sp - 1u];
                if (e->dirty || e->kind > RV_E_CONST) rv_mat(t, e, t->sp - 1u);
                break;
            }
            case 0xFC: {
                uint32_t sub = wasm__read_leb128_u32(&r);
                if (sub <= 7) {
                    static const rv_class_t from[8] = { RV_C_F32, RV_C_F32, RV_C_F64, RV_C_F64,
                                                        RV_C_F32, RV_C_F32, RV_C_F64, RV_C_F64 };
                    rv_un(t, RV_i32_sat_f32_s_s + sub * 2u, from[sub], RV_C_INT);
                } else if (sub == 10) {
                    if (r.ptr[0] || r.ptr[1]) return 0;
                    r.ptr += 2;
                    rv_bulk(t, 0);
                } else if (sub == 11) {
                    if (r.ptr[0]) return 0;
                    r.ptr++;
                    rv_bulk(t, 1);
                } else {
                    return 0;
                }
                break;
            }
            default:
                if (op >= 0x28 && op <= 0x3E) {
                    wasm__memarg_t m;
                    if (wasm__read_memarg(&r, &m) != WASM_OK || m.memory_index != 0) return 0;
                    if (!(op < 0x36 ? rv_load(t, op, m.offset) : rv_store(t, op, m.offset))) return 0;
                } else if ((op >= 0x46 && op <= 0x5A) || (op >= 0x6A && op <= 0x78) || (op >= 0x7C && op <= 0x8A)) {
                    rv_int_bin(t, op);
                } else if (op >= 0x5B && op <= 0x60) {
                    rv_flt_bin(t, RV_f32_eq_ss + (op - 0x5Bu) * 6u, RV_C_F32, 1, op - 0x5Bu);
                } else if (op >= 0x61 && op <= 0x66) {
                    rv_flt_bin(t, RV_f64_eq_ss + (op - 0x61u) * 6u, RV_C_F64, 1, op - 0x61u);
                } else if (op >= 0x92 && op <= 0x98) {
                    rv_flt_bin(t, RV_f32_add_ss + (op - 0x92u) * 6u, RV_C_F32, 0, 0);
                } else if (op >= 0xA0 && op <= 0xA6) {
                    rv_flt_bin(t, RV_f64_add_ss + (op - 0xA0u) * 6u, RV_C_F64, 0, 0);
                } else if ((op >= 0x67 && op <= 0xBB) || (op >= 0xC0 && op <= 0xC4)) {
                    rv_class_t from, to;
                    uint32_t un = rv_un_op(op, &from, &to);
                    rv_un(t, un, from, to);
                } else {
                    return 0;
                }
                break;
        }
        if (dead) {
            rv_ctl_t* c = &t->ctl[t->cp - 1u];
            rv_skip_dead(&r);
            if (r.ptr >= r.end) return 0;
            rv_forget(t);
            if (*r.ptr++ == 0x05) {
                rv_bind(t, &c->if_fixup);
                rv_reset_stack(t, c, c->params);
            } else {
                if (c->op == 0) return !t->failed;
                rv_bind(t, &c->if_fixup);
                rv_bind(t, &c->fixups);
                rv_reset_stack(t, c, c->results);
                t->cp--;
            }
        }
    }
    return 0;
}

/* Retargets branches to a jump at that jump's target, and turns jumps to a return into the return. */
static void rv_thread(rv_tr_t* t) {
    const uint64_t br = rv_word(RV_br);
    const uint64_t rets[5] = { rv_word(RV_ret0), rv_word(RV_ret_s), rv_word(RV_ret_f64), rv_word(RV_ret_f32),
                               rv_word(RV_retn) };
    uint32_t n = t->num_branches;
    uint32_t i, j;

    for (i = 0; i < n; i += 2u) {
        uint32_t word = t->branches[i];
        uint32_t base = t->branches[i + 1u];
        uint32_t target = (uint32_t)((int32_t)base + (int32_t)(uint32_t)(t->code[word] >> 32));
        uint32_t hops;

        for (hops = 0; hops < 8u && t->code[target] == br; hops++)
            target = (uint32_t)((int32_t)target + (int32_t)(uint32_t)(t->code[target + 1u] >> 32));
        if (hops) t->code[word] = (uint32_t)t->code[word] | ((uint64_t)(uint32_t)((int32_t)target - (int32_t)base) << 32);
    }
    for (i = 0; i < n; i += 2u) {
        uint32_t base = t->branches[i + 1u];
        uint32_t target;

        if (t->code[base] != br) continue;
        target = (uint32_t)((int32_t)base + (int32_t)(uint32_t)(t->code[base + 1u] >> 32));
        for (j = 0; j < 5u; j++) {
            if (t->code[target] != rets[j]) continue;
            t->code[base] = t->code[target];
            t->code[base + 1u] = t->code[target + 1u];
            break;
        }
    }
}

static void rv_translate(rv_vm_t* vm, uint32_t fi) {
    static uint64_t unsupported[2];
    rv_func_t* f = &vm->funcs[fi];
    rv_tr_t t;

    memset(&t, 0, sizeof(t));
    t.vm = vm;
    t.mod = vm->mod;
    t.mem64 = vm->memory && vm->memory->is_64;
    if (rv_body(&t, fi) && t.nl + 4u + t.max_sp < 65536u) {
        if (RV_FUSE) rv_thread(&t);
        f->code = (const uint64_t*)realloc(t.code, (size_t)t.len * sizeof(uint64_t));
        f->num_words = t.len;
        f->frame_slots = t.nl + 4u + t.max_sp;
        f->ret_slot = t.nl;
        if (t.zero_lo != RV_NONE) {
            f->zero_start = t.zero_lo;
            f->zero_end = t.zero_hi;
        }
    } else {
        unsupported[0] = rv_word(RV_unsupported);
        f->code = unsupported;
        f->frame_slots = 4;
        vm->num_unsupported++;
        free(t.code);
    }
    free(t.stk);
    free(t.ctl);
    free(t.fix);
    free(t.init);
    free(t.init_log);
    free(t.branches);
}

#endif
