#include "lower_control.h"
#include "lower_exceptions.h"
#include "lower_gc.h"
#include "lower_scalar.h"
#include "run.h"
#include "../internal/slot.h"
#include "../module.h"
#include "../types/canonical.h"
#include <string.h>


/* Values a branch moves with one op rather than one for each. */
#define WASM__MOVE_BLOCK 8u

static void wasm__lower_add_fixup(wasm__lower_t* t, uint32_t* chain, uint32_t word, uint32_t base) {
    void* fixups = t->fixups;

    if (!wasm__lower_reserve(t, &fixups, &t->fixups_cap, t->num_fixups + 1u, sizeof(*t->fixups))) return;
    t->fixups = (wasm__fixup_t*)fixups;
    t->fixups[t->num_fixups].word = word;
    t->fixups[t->num_fixups].base = base;
    t->fixups[t->num_fixups].next = *chain;
    *chain = ++t->num_fixups;
}

static uint64_t wasm__lower_with_distance(uint64_t word, uint32_t base, uint32_t target) {
    return (word & UINT64_C(0xFFFFFFFF)) | ((uint64_t)(target - base) << 32);
}

/* Makes the branch whose distance word word holds go from base to target. */
static void wasm__lower_set_distance(wasm__lower_t* t, uint32_t word, uint32_t base, uint32_t target) {
    void* branches = t->branches;

    if (t->failed) return;
    if (!wasm__lower_reserve(t, &branches, &t->branches_cap, t->num_branches + 2u, sizeof(*t->branches))) return;
    t->branches = (uint32_t*)branches;
    t->branches[t->num_branches++] = word;
    t->branches[t->num_branches++] = base;
    t->code[word] = wasm__lower_with_distance(t->code[word], base, target);
}

/* Makes the branches of chain arrive here. */
static void wasm__lower_bind(wasm__lower_t* t, uint32_t* chain) {
    uint32_t i = *chain;

    if (i == 0) return;
    for (; i != 0; i = t->fixups[i - 1u].next)
        wasm__lower_set_distance(t, t->fixups[i - 1u].word, t->fixups[i - 1u].base, t->len);
    *chain = 0;
    wasm__lower_forget(t);
    wasm__lower_end_charge(t);
}

WASM_PRIVATE void wasm__lower_aim(wasm__lower_t* t, wasm__block_t* block, uint32_t word, uint32_t base) {
    if (block->opcode == 0x03)
        wasm__lower_set_distance(t, word, base, block->start);
    else
        wasm__lower_add_fixup(t, &block->fixups, word, base);
}

static const wasm_valtype_t* wasm__lower_results(const wasm__block_t* block) {
    return block->results ? block->results : &block->inline_result;
}

static uint32_t wasm__lower_arity(const wasm__block_t* block) {
    return block->opcode == 0x03 ? block->num_params : block->num_results;
}

WASM_PRIVATE uint32_t wasm__lower_label_home(const wasm__lower_t* t, const wasm__block_t* block) {
    return block->height > 0 ? t->stack[block->height - 1u].home + t->stack[block->height - 1u].slots
                             : t->num_local_slots;
}

/* Returns the block label depth names. */
static wasm__block_t* wasm__lower_label(wasm__lower_t* t, uint32_t depth) {
    return &t->blocks[t->num_blocks - 1u - depth];
}

/* Returns the type index of the last of count values with reftypes, or UINT32_MAX if it has none. */
static uint32_t wasm__lower_last_type(const wasm_reftype_t* reftypes, uint32_t count) {
    return count > 0 && reftypes && reftypes[count - 1u].has_type_index ? reftypes[count - 1u].type_index : UINT32_MAX;
}

WASM_PRIVATE void wasm__lower_open(wasm__lower_t* t, uint8_t opcode, const wasm__blocktype_t* type) {
    const wasm__block_t* outer = t->num_blocks > 0 ? &t->blocks[t->num_blocks - 1u] : NULL;
    wasm__block_t* block = &t->blocks[t->num_blocks++];

    memset(block, 0, sizeof(*block));
    if (outer) block->catch_depth = outer->catch_depth + outer->in_catch;
    block->cont_type = opcode == 0x03 ? wasm__lower_last_type(type->param_reftypes, type->param_arity)
                                      : wasm__lower_last_type(type->result_reftypes, type->result_arity);
    block->opcode = opcode;
    block->height = t->sp - type->param_arity;
    block->num_params = type->param_arity;
    block->num_results = type->result_arity;
    block->params = type->params;
    block->results = type->results == &type->inline_result ? NULL : type->results;
    block->inline_result = type->inline_result;
    block->start = t->len;
    block->init_mark = t->num_init;
}

WASM_PRIVATE void wasm__lower_open_body(wasm__lower_t* t, const wasm_functype_t* type) {
    wasm__blocktype_t block;

    memset(&block, 0, sizeof(block));
    block.result_arity = type->num_results;
    block.results = type->results;
    block.result_reftypes = type->result_reftypes;
    wasm__lower_open(t, 0, &block);
}

WASM_PRIVATE void wasm__lower_restart(wasm__lower_t* t, const wasm__block_t* block) {
    t->sp = block->height;
    if (t->settled > t->sp) t->settled = t->sp;
    while (t->num_init > block->init_mark) t->init[t->init_log[--t->num_init]] = 0;
}

static wasm__cond_t wasm__lower_pop_cond(wasm__lower_t* t) {
    wasm__cond_t cond;

    cond.counter = 0;
    cond.value = wasm__lower_pop(t);
    cond.test = t->last;
    if (cond.value.kind == WASM__E_TEMP && t->last.dst == cond.value.slot &&
        (t->last.kind == WASM__LAST_INT_CMP || t->last.kind == WASM__LAST_FLT_CMP || t->last.kind == WASM__LAST_AND ||
         t->last.kind == WASM__LAST_REF_TEST))
        wasm__lower_undo(t);
    else
        cond.test.kind = WASM__LAST_NONE;
    return cond;
}

/* Returns whether a count op makes the comparison cmp. */
static int wasm__lower_can_count(uint32_t cmp) {
    return cmp >= 1u && cmp <= 5u;
}

/* Emits the op that adds step to the local test compares and goes to target, back words past the start of a loop, if test
 * then holds. */
static void wasm__lower_count(wasm__lower_t* t, const wasm__loop_test_t* test, int64_t step, uint32_t back) {
    uint32_t op = (test->is_64 ? WASM__OP_count64_ne_s : WASM__OP_count32_ne_s) + (test->cmp - 1u) * 2u + test->is_imm;

    wasm__lower_trap_op(t, op, wasm__lower_pack(test->x, test->y, 0));
    wasm__lower_word(t, (uint32_t)step | ((uint64_t)back << 32));
    wasm__lower_def(t, test->x, WASM__ACC_INT);
    t->last.kind = WASM__LAST_NONE;
}

/* Records test, which the two-word branch just emitted is taken on, in the loops that start with it. */
static void wasm__lower_note_loop_test(wasm__lower_t* t, const wasm__loop_test_t* test) {
    uint32_t i;

    for (i = t->num_blocks; i > 0 && t->blocks[i - 1u].start == t->last.at; i--) t->blocks[i - 1u].leave = *test;
}

/* Emits a branch taken if cond is nonzero or, if on_zero, zero. Returns the index of its distance word, the one
 * after the op's first; is_loop marks a branch that polls. */
static uint32_t wasm__lower_cond_branch(wasm__lower_t* t, wasm__cond_t* cond, int on_zero, int is_loop) {
    const wasm__last_op_t* test = &cond->test;
    uint32_t x = test->x.slot;
    uint32_t y = test->y.slot;
    uint64_t operands;
    int64_t imm = 0;
    int has_word = 0;
    wasm__loop_test_t count;
    uint32_t op;

    memset(&count, 0, sizeof(count));

    if (test->kind == WASM__LAST_REF_TEST) {
        wasm__lower_ref_branch(t, test, on_zero, is_loop);
        wasm__lower_end_charge(t);
        return t->last.at + 1u;
    }
    if (test->kind == WASM__LAST_INT_CMP) {
        uint32_t cmp = on_zero ? wasm__lower_inverse_cmp(test->cmp) : test->cmp;

        op = (test->is_64 ? WASM__OP_b_i64_eq_ss : WASM__OP_b_i32_eq_ss) + cmp * 14u;
        operands = wasm__lower_pack(x, y, 0);
        if (test->y.kind == WASM__E_CONST) {
            imm = test->is_64 ? (int64_t)test->y.imm : (int64_t)(int32_t)(uint32_t)test->y.imm;
            has_word = !wasm__lower_fits16(imm);
            op += (has_word ? (is_loop ? 12u : 10u) : (is_loop ? 8u : 3u)) + (t->acc.i == x);
            operands = wasm__lower_pack(wasm__lower_use(t, x, 0), has_word ? 0u : (uint32_t)imm, 0);
        } else {
            op += (is_loop ? 5u : 0u) + wasm__lower_variant(t->acc.i, x, y);
        }
        if (!has_word && t->gap == WASM__NO_SLOT && test->x.kind == WASM__E_LOCAL && !test->x.dirty) {
            count.is_known = 1;
            count.is_64 = (uint8_t)test->is_64;
            count.is_imm = test->y.kind == WASM__E_CONST;
            count.cmp = (uint8_t)cmp;
            count.x = x;
            count.y = count.is_imm ? (uint32_t)imm : y;
        }
        if (is_loop && count.is_known && wasm__lower_can_count(cmp) && t->add.kind == WASM__LAST_ADD && t->add.at + 2u == t->len &&
            t->last.at == t->add.at + 2u && t->add.dst == x && t->add.is_64 == test->is_64 && (count.is_imm || y != x)) {
            t->last = t->add;
            wasm__lower_undo(t);
            wasm__lower_count(t, &count, (int64_t)t->add.x.imm, 0);
            t->add.kind = WASM__LAST_NONE;
            cond->counter = x + 1u;
            wasm__lower_end_charge(t);
            return t->last.at + 1u;
        }
        if (!is_loop && !has_word && count.is_known == 0 && test->x.kind == WASM__E_TEMP && !test->x.dirty &&
            test->y.kind == WASM__E_CONST && t->load.op.kind != WASM__LAST_NONE && t->load.op.at + 2u == t->len &&
            t->last.at == t->len && t->load.op.dst == x) {
            uint32_t first = t->load.load == 5u   ? WASM__OP_b_ld_u8_eq_32
                             : t->load.load == 0u ? WASM__OP_b_ld_u32_eq_32
                                                  : WASM__OP_b_ld_u64_eq_32;

            if (cmp <= 1u && (t->load.load == 5u || t->load.load <= 1u) && (t->load.load == 1u) == (test->is_64 != 0)) {
                wasm__lower_replace_load(t, first + cmp * 2u + (t->mem_64 != 0),
                                         wasm__lower_pack(t->load.slot, (uint32_t)imm, 0));
                wasm__lower_end_charge(t);
                return t->last.at + 1u;
            }
        }
    } else if (test->kind == WASM__LAST_FLT_CMP) {
        op = (test->is_64 ? WASM__OP_b_f64_eq_nz_ss : WASM__OP_b_f32_eq_nz_ss) + test->cmp * 12u + (on_zero ? 6u : 0u) +
             (is_loop ? 3u : 0u) + wasm__lower_variant(test->is_64 ? t->acc.f64 : t->acc.f32, x, y);
        operands = wasm__lower_pack(x, y, 0);
    } else if (test->kind == WASM__LAST_AND) {
        op = (on_zero ? WASM__OP_b_tst_z_s : WASM__OP_b_tst_nz_s) + (is_loop ? 2u : 0u) + (t->acc.i == x);
        operands = wasm__lower_pack(x, (uint32_t)test->y.imm, 0);
    } else {
        x = wasm__lower_slot(t, &cond->value);
        op = (on_zero ? WASM__OP_br_z_s : WASM__OP_br_nz_s) + (is_loop ? 2u : 0u) + (t->acc.i == x);
        operands = wasm__lower_use(t, x, 0);
    }
    if (is_loop)
        wasm__lower_trap_op(t, op, operands);
    else
        wasm__lower_op(t, op, operands);
    if (has_word) wasm__lower_word(t, (uint64_t)imm);
    if (count.is_known) wasm__lower_note_loop_test(t, &count);
    wasm__lower_end_charge(t);
    return t->last.at + 1u;
}

/* Emits a return of nothing, or of the value in slot if that is not WASM__NO_SLOT, that also sets the global the last op
 * does, which it replaces. */
static void wasm__lower_set_global_return(wasm__lower_t* t, uint32_t slot) {
    const wasm__last_op_t set = t->last;
    uint32_t op = slot == WASM__NO_SLOT ? (set.is_64 ? WASM__OP_gset64_ret0 : WASM__OP_gset32_ret0)
                                        : (set.is_64 ? WASM__OP_gset64_ret : WASM__OP_gset32_ret);

    wasm__lower_undo(t);
    wasm__lower_op(t, op, wasm__lower_pack(set.x.slot, slot == WASM__NO_SLOT ? 0u : slot, (uint32_t)set.x.imm));
    wasm__lower_reloc(t, WASM__RELOC_CELL, set.cmp);
}

/* Emits a return of the top operands, which it leaves as they are. */
static void wasm__lower_return(wasm__lower_t* t) {
    const wasm__block_t* body = &t->blocks[0];
    uint32_t count = body->num_results;

    wasm__lower_drop_held(t, body);
    if (count == 0) {
        if (t->last.kind == WASM__LAST_SET_GLOBAL)
            wasm__lower_set_global_return(t, WASM__NO_SLOT);
        else
            wasm__lower_op(t, WASM__OP_ret0, 0);
    } else if (count == 1) {
        wasm_valtype_t type = wasm__lower_results(body)[0];
        wasm__operand_t e = t->stack[t->sp - 1u];
        uint32_t slot = wasm__lower_clean_slot(t, &e);
        uint32_t op = type == WASM_TYPE_F64    ? WASM__OP_ret_f64
                      : type == WASM_TYPE_F32  ? WASM__OP_ret_f32
                      : type == WASM_TYPE_V128 ? WASM__OP_ret_v
                      : t->acc.i == slot       ? WASM__OP_ret_a
                                               : WASM__OP_ret_s;

        if (t->last.kind == WASM__LAST_SET_GLOBAL && (op == WASM__OP_ret_a || op == WASM__OP_ret_s)) {
            wasm__lower_set_global_return(t, slot);
            return;
        }
        slot = type == WASM_TYPE_V128 ? wasm__lower_use_v128(t, slot, 0) : wasm__lower_use(t, slot, 0);
        wasm__lower_op(t, op, slot);
    } else {
        uint32_t slot = t->stack[t->sp - count].home;
        uint32_t slots = wasm__lower_next_home(t) - slot;
        uint32_t i;

        for (i = t->sp - count; i < t->sp; i++) {
            wasm__operand_t e = t->stack[i];

            wasm__lower_settle(t, &e);
        }
        if (t->gap != WASM__NO_SLOT) {
            wasm__lower_op(t, WASM__OP_movn, (uint64_t)wasm__lower_position(t, slot) << 32);
            wasm__lower_word(t, slots);
            slot = 0;
        }
        wasm__lower_op(t, WASM__OP_retn, wasm__lower_pack(slot, 0, slots));
    }
}

/* Returns whether a branch to block's label, readied by wasm__lower_prepare_jump, leaves the operands in place. */
static int wasm__lower_in_place(const wasm__lower_t* t, const wasm__block_t* block) {
    uint32_t count = wasm__lower_arity(block);
    uint32_t i;

    if (wasm__lower_leaves_held(t, block)) return 0;
    if (count == 0) return 1;
    if (block->height + count != t->sp) return 0;
    if (count > WASM__MOVE_BLOCK) return 1;
    for (i = block->height; i < t->sp; i++) {
        if (t->stack[i].kind != WASM__E_TEMP || t->stack[i].dirty) return 0;
    }
    return 1;
}

WASM_PRIVATE void wasm__lower_goto(wasm__lower_t* t, wasm__block_t* block) {
    int is_loop = block->opcode == 0x03;
    uint32_t kind = t->last.kind;

    if (is_loop && block->leave.is_known && wasm__lower_can_count(wasm__lower_inverse_cmp(block->leave.cmp)) &&
        (kind != WASM__LAST_ADD || (t->last.dst == block->leave.x && t->last.is_64 == block->leave.is_64 &&
                                    (block->leave.is_imm || block->leave.y != block->leave.x)))) {
        wasm__loop_test_t test = block->leave;
        int64_t step = 0;

        if (kind == WASM__LAST_ADD) {
            step = (int64_t)t->last.x.imm;
            wasm__lower_undo(t);
        }
        test.cmp = (uint8_t)wasm__lower_inverse_cmp(test.cmp);
        wasm__lower_count(t, &test, step, 2);
        wasm__lower_set_distance(t, t->last.at + 1u, t->last.at, block->start + 2u);
        wasm__lower_trap_op(t, WASM__OP_brl, 0);
    } else if (is_loop && kind == WASM__LAST_ADD) {
        wasm__last_op_t add = t->last;

        wasm__lower_undo(t);
        wasm__lower_trap_op(t, add.is_64 ? WASM__OP_add64_brl : WASM__OP_add32_brl,
                            wasm__lower_pack(add.x.slot, (uint32_t)add.x.imm, 0));
    } else if (!is_loop && kind == WASM__LAST_MOV) {
        uint64_t operands = t->code[t->last.at + 1u];

        wasm__lower_undo(t);
        wasm__lower_op(t, WASM__OP_mov_br, operands);
    } else if (!is_loop && kind == WASM__LAST_CONST &&
               wasm__lower_fits16((int64_t)t->code[t->last.at + 1u] >> 32)) {
        uint32_t dst = t->last.dst;
        uint32_t imm = (uint32_t)(t->code[t->last.at + 1u] >> 32);

        wasm__lower_undo(t);
        wasm__lower_op(t, WASM__OP_const_br, wasm__lower_pack(dst, imm, 0));
    } else if (is_loop) {
        wasm__lower_trap_op(t, WASM__OP_brl, 0);
    } else {
        wasm__lower_op(t, WASM__OP_br, 0);
    }
    wasm__lower_aim(t, block, t->last.at + 1u, t->last.at);
}

/* Emits an unconditional branch to label depth, readied by wasm__lower_prepare_jump, leaving the operands as they
 * are. */
static void wasm__lower_jump(wasm__lower_t* t, uint32_t depth) {
    wasm__block_t* block = wasm__lower_label(t, depth);
    uint32_t count = wasm__lower_arity(block);
    uint32_t dst;
    uint32_t i;

    if (block->opcode == 0) {
        wasm__lower_return(t);
        return;
    }
    wasm__lower_drop_held(t, block);
    dst = wasm__lower_label_home(t, block);
    if (count > WASM__MOVE_BLOCK) {
        uint32_t src = t->stack[t->sp - count].home;

        if (src != dst) {
            wasm__lower_op(t, WASM__OP_movn, (uint64_t)wasm__lower_position(t, dst) |
                                                ((uint64_t)wasm__lower_position(t, src) << 32));
            wasm__lower_word(t, t->stack[t->sp - 1u].home + t->stack[t->sp - 1u].slots - src);
        }
    } else {
        for (i = t->sp - count; i < t->sp; i++) {
            wasm__lower_put(t, &t->stack[i], dst);
            dst += t->stack[i].slots;
        }
    }
    wasm__lower_goto(t, block);
}

/* Must run before the code splits into the path that branches to label depth and any other. */
static void wasm__lower_prepare_jump(wasm__lower_t* t, uint32_t depth) {
    uint32_t count = wasm__lower_arity(wasm__lower_label(t, depth));

    if (count > WASM__MOVE_BLOCK) wasm__lower_settle_top(t, count);
}

WASM_PRIVATE void wasm__lower_br_if(wasm__lower_t* t, uint32_t depth, wasm__cond_t cond) {
    wasm__block_t* block = wasm__lower_label(t, depth);
    uint32_t skip = 0;
    uint32_t word;

    wasm__lower_prepare_jump(t, depth);
    if (block->opcode != 0 && wasm__lower_in_place(t, block)) {
        word = wasm__lower_cond_branch(t, &cond, 0, block->opcode == 0x03);
        if (cond.counter != 0 && cond.counter == block->counter) {
            t->code[word + 1u] |= UINT64_C(2) << 32;
            wasm__lower_set_distance(t, word, word - 1u, block->start + 2u);
        } else {
            wasm__lower_aim(t, block, word, word - 1u);
        }
        return;
    }
    word = wasm__lower_cond_branch(t, &cond, 1, 0);
    wasm__lower_add_fixup(t, &skip, word, word - 1u);
    wasm__lower_jump(t, depth);
    wasm__lower_bind(t, &skip);
}

static void wasm__lower_br_table(wasm__lower_t* t) {
    uint32_t count = wasm__read_leb128_u32(&t->r);
    const uint8_t* labels = t->r.ptr;
    uint32_t id = ++t->num_tables;
    wasm__operand_t index;
    uint32_t slot;
    uint32_t at;
    uint32_t i;

    (void)wasm__lower_slot(t, &t->stack[t->sp - 1u]);
    index = wasm__lower_pop(t);
    wasm__lower_prepare_jump(t, wasm__read_leb128_u32(&t->r));
    slot = index.slot;
    at = t->acc.i == slot;
    slot = wasm__lower_use(t, slot, 0);
    wasm__lower_trap_op(t, WASM__OP_br_table_s + at, wasm__lower_pack(slot, 0, count));
    at = t->last.at;
    for (i = 0; i <= count && !t->failed; i++) wasm__lower_word(t, 0);
    t->r.ptr = labels;
    for (i = 0; i <= count && !t->failed; i++) {
        uint32_t depth = wasm__read_leb128_u32(&t->r);
        wasm__block_t* block = wasm__lower_label(t, depth);

        if (block->opcode != 0 && wasm__lower_in_place(t, block)) {
            wasm__lower_aim(t, block, at + 2u + i, at);
            continue;
        }
        if (block->table_mark != id) {
            block->table_mark = id;
            block->table_jump = t->len;
            wasm__lower_forget(t);
            wasm__lower_jump(t, depth);
        }
        wasm__lower_set_distance(t, at + 2u + i, at, block->table_jump);
    }
    t->is_dead = 1;
}

/* Which function a call runs. */
typedef enum { WASM__CALL_FUNC, WASM__CALL_IMPORT, WASM__CALL_INDIRECT, WASM__CALL_REF } wasm__call_kind_t;

/* Emits a call of a function whose frame starts at slot base, in place of the last op too if that sets arguments. */
static void wasm__lower_direct_call(wasm__lower_t* t, const wasm_func_t* func, uint32_t base) {
    wasm__frame_entry_t entry;
    uint32_t framed = !t->is_metered && !wasm__lower_plainly(t) && wasm__lower_read_entry(t->mod, func, &entry) &&
                              entry.is_64 ? WASM__OP_call_framed - WASM__OP_call : 0u;
    uint64_t moves = t->last.kind != WASM__LAST_NONE ? t->code[t->last.at + 1u] : 0u;
    uint32_t first = (uint32_t)(moves & 0xFFFFu) - base;
    uint32_t second = t->last.kind == WASM__LAST_MOV2 ? (uint32_t)(moves >> 32 & 0xFFFFu) - base : first;
    uint32_t from = (uint32_t)(moves >> 16) & 0xFFFFu;

    if ((t->last.kind == WASM__LAST_MOV || t->last.kind == WASM__LAST_MOV2) && first <= 0xFFu && second <= 0xFFu) {
        uint32_t second_from = t->last.kind == WASM__LAST_MOV2 ? (uint32_t)(moves >> 48) : from;

        wasm__lower_undo(t);
        wasm__lower_trap_op(t, WASM__OP_call_mov + framed, wasm__lower_pack4(base, from, second_from, first | (second << 8)));
    } else if (t->last.kind == WASM__LAST_CONST && first <= 0xFFu && wasm__lower_fits16((int64_t)moves >> 32)) {
        wasm__lower_undo(t);
        wasm__lower_trap_op(t, WASM__OP_call_const + framed, wasm__lower_pack4(base, (uint32_t)(moves >> 32), 0, first));
    } else {
        wasm__lower_trap_op(t, WASM__OP_call + framed, wasm__lower_pack(base, 0, 0));
    }
}

/* Emits a call through type type_idx; index is the function, or the table of an indirect call, whose element
 * index, like the function reference of a call_ref, is the top operand. */
static void wasm__lower_call(wasm__lower_t* t, wasm__call_kind_t kind, uint32_t index, uint32_t type_idx, int is_tail) {
    static const uint32_t ops[4] = { WASM__OP_call, WASM__OP_call_import, WASM__OP_call_indirect_s, WASM__OP_call_ref_s };
    static const uint32_t wide_ops[4] = { WASM__OP_call_w, WASM__OP_call_w, WASM__OP_call_indirect_w,
                                          WASM__OP_call_ref_w };
    static const uint32_t tail_ops[4] = { WASM__OP_tail_call, WASM__OP_tail_import, WASM__OP_tail_indirect,
                                          WASM__OP_tail_ref };
    const wasm_functype_t* type = wasm__module_functype(t->mod, type_idx);
    int is_dynamic = kind == WASM__CALL_INDIRECT || kind == WASM__CALL_REF;
    int is_wide = t->gap != WASM__NO_SLOT;
    int in_acc = 0;
    uint32_t callee = WASM__NO_SLOT; /* slot of the element index or function reference */
    uint32_t base;

    if (is_tail) wasm__lower_drop_held(t, &t->blocks[0]);
    if (is_dynamic) {
        callee = wasm__lower_slot(t, &t->stack[t->sp - 1u]);
        (void)wasm__lower_pop(t);
    }
    wasm__lower_settle_refs(t);
    wasm__lower_settle_top(t, type->num_params);
    wasm__lower_guard(t);
    base = type->num_params > 0 ? t->stack[t->sp - type->num_params].home : wasm__lower_next_home(t);
    if (is_dynamic) {
        in_acc = t->acc.i == callee;
        if (!in_acc && (is_wide || is_tail)) {
            wasm__lower_op(t, WASM__OP_lda, wasm__lower_position(t, callee));
            in_acc = 1;
        }
    }
    base = wasm__lower_position(t, base);
    if (is_tail) {
        uint32_t slots = wasm__valtypes_slots(type->params, type->num_params);

        wasm__lower_trap_op(t, tail_ops[kind], (uint64_t)base | ((uint64_t)slots << 32));
    } else if (is_wide) {
        wasm__lower_trap_op(t, wide_ops[kind], (uint64_t)base | ((uint64_t)type_idx << 32));
    } else if (kind == WASM__CALL_FUNC) {
        wasm__lower_direct_call(t, &t->mod->funcs[index], base);
    } else {
        wasm__lower_trap_op(t, ops[kind] + (in_acc ? 1u : 0u),
                            wasm__lower_pack(base, is_dynamic ? callee : 0u, type_idx));
    }
    if (!is_dynamic) wasm__lower_reloc(t, WASM__RELOC_FUNC, index);
    if (kind == WASM__CALL_INDIRECT) wasm__lower_reloc(t, WASM__RELOC_TABLE, index);
    if (is_tail) {
        if (is_dynamic) wasm__lower_word(t, type_idx);
        t->is_dead = 1;
        return;
    }
    wasm__lower_forget(t);
    wasm__lower_end_charge(t);
    t->sp -= type->num_params;
    if (t->settled > t->sp) t->settled = t->sp;
    if (type->num_results == 1 && type->results[0] != WASM_TYPE_V128 && !is_wide) {
        uint32_t slot = wasm__lower_next_home(t);

        if (type->results[0] == WASM_TYPE_F64)
            t->acc.f64 = slot;
        else if (type->results[0] == WASM_TYPE_F32)
            t->acc.f32 = slot;
        else
            t->acc.i = slot;
    }
    wasm__lower_push_types(t, type->results, type->num_results);
}

/* Returns whether the first or second instruction t's reader comes to is a get of the local at slot, after only gets. */
static int wasm__lower_gets_next(const wasm__lower_t* t, uint32_t slot) {
    wasm__reader_t r = t->r;
    uint32_t i;

    for (i = 0; i < 2u && *r.ptr == 0x20; i++) {
        uint32_t index;

        r.ptr++;
        index = wasm__read_leb128_u32(&r);
        if ((t->local_slots ? t->local_slots[index] : index) == slot) return 1;
    }
    return 0;
}

/* Emits the load of the counter of the loop just opened into the accumulator, if it has one that is needed at once. */
static void wasm__lower_load_counter(wasm__lower_t* t) {
    uint32_t counter;

    while (t->arm_cursor < t->num_arms && t->arms[t->arm_cursor].start < t->at) t->arm_cursor++;
    if (t->arm_cursor == t->num_arms || t->arms[t->arm_cursor].start != t->at || t->is_metered) return;
    counter = t->arms[t->arm_cursor].counter;
    if (counter == 0 || !wasm__lower_gets_next(t, counter - 1u)) return;
    wasm__lower_op(t, WASM__OP_lda, counter - 1u);
    t->blocks[t->num_blocks - 1u].counter = counter;
    t->acc.i = counter - 1u;
}

/* Translates block, loop, or if. */
static void wasm__lower_block(wasm__lower_t* t, uint8_t op) {
    wasm__blocktype_t type;
    wasm__cond_t cond;
    uint32_t word;

    if (wasm__read_blocktype(t->mod, &t->r, &type) != WASM_OK) {
        t->r.malformed = 1;
        return;
    }
    memset(&cond, 0, sizeof(cond));
    if (op == 0x04) cond = wasm__lower_pop_cond(t);
    wasm__lower_settle_all(t);
    wasm__lower_settle_top(t, type.param_arity);
    if (op != 0x04) {
        if (op == 0x03) {
            for (word = t->sp - type.param_arity; word < t->sp; word++) t->stack[word].bits = 0;
            wasm__lower_forget(t);
            wasm__lower_end_charge(t);
            wasm__lower_mark(t, (uint32_t)(t->r.ptr - t->func->code));
        }
        wasm__lower_open(t, op, &type);
        if (op == 0x03) wasm__lower_load_counter(t);
        return;
    }
    if (*t->r.ptr == 0x0C && type.param_arity == 0 && !t->is_metered && !wasm__lower_plainly(t)) {
        wasm__reader_t next = t->r;
        uint32_t depth;

        next.ptr++;
        depth = wasm__read_leb128_u32(&next);
        if (*next.ptr == 0x05 || *next.ptr == 0x0B) {
            wasm__lower_open(t, 0x02, &type);
            t->at = (uint32_t)(t->r.ptr - t->func->code);
            wasm__lower_br_if(t, depth, cond);
            t->r.ptr = next.ptr + (*next.ptr == 0x05);
            return;
        }
    }
    word = wasm__lower_cond_branch(t, &cond, 1, 0);
    wasm__lower_open(t, op, &type);
    wasm__lower_add_fixup(t, &t->blocks[t->num_blocks - 1u].if_fixup, word, word - 1u);
}

static void wasm__lower_else(wasm__lower_t* t) {
    wasm__block_t* block = &t->blocks[t->num_blocks - 1u];

    if (!t->is_dead) {
        wasm__lower_settle_top(t, block->num_results);
        wasm__lower_goto(t, block);
    }
    t->is_dead = 0;
    wasm__lower_forget(t);
    wasm__lower_end_charge(t);
    wasm__lower_bind(t, &block->if_fixup);
    wasm__lower_restart(t, block);
    wasm__lower_push_types(t, block->params, block->num_params);
    t->settled = t->sp;
}

/* Makes everything that goes to the end of block arrive here, with its results as the operands above its height. */
static void wasm__lower_arrive(wasm__lower_t* t, wasm__block_t* block) {
    wasm__lower_bind(t, &block->if_fixup);
    wasm__lower_bind(t, &block->fixups);
    wasm__lower_land(t, block);
    wasm__lower_restart(t, block);
    wasm__lower_push_types(t, wasm__lower_results(block), block->num_results);
}

WASM_PRIVATE void wasm__lower_end_block(wasm__lower_t* t) {
    wasm__block_t* block = &t->blocks[t->num_blocks - 1u];

    if (t->is_dead) {
        wasm__lower_forget(t);
        wasm__lower_end_charge(t);
    } else {
        wasm__lower_settle_top(t, block->num_results);
        wasm__lower_drop_held(t, block);
    }
    t->is_dead = 0;
    wasm__lower_end_covered(t, block);
    wasm__lower_arrive(t, block);
    t->num_blocks--;
}

static void wasm__lower_end(wasm__lower_t* t) {
    wasm__block_t* block = &t->blocks[t->num_blocks - 1u];

    if (block->opcode != 0) {
        wasm__lower_end_block(t);
        return;
    }
    if (!t->is_dead) wasm__lower_return(t);
    wasm__lower_end_covered(t, block);
    if (block->fixups != 0 || block->landings != 0) {
        wasm__lower_arrive(t, block);
        wasm__lower_return(t);
    }
    t->is_done = 1;
}

WASM_PRIVATE void wasm__lower_control(wasm__lower_t* t, uint8_t op) {
    switch (op) {
        case 0x00:
            wasm__lower_trap_op(t, WASM__OP_unreachable, 0);
            t->is_dead = 1;
            break;
        case 0x01:
            break;
        case 0x02:
        case 0x03:
        case 0x04:
            wasm__lower_block(t, op);
            break;
        case 0x05:
            wasm__lower_else(t);
            break;
        case 0x0B:
            wasm__lower_end(t);
            break;
        case 0x0C: {
            uint32_t depth = wasm__read_leb128_u32(&t->r);

            wasm__lower_prepare_jump(t, depth);
            wasm__lower_jump(t, depth);
            t->is_dead = 1;
            break;
        }
        case 0x0D:
            wasm__lower_br_if(t, wasm__read_leb128_u32(&t->r), wasm__lower_pop_cond(t));
            break;
        case 0x0E:
            wasm__lower_br_table(t);
            break;
        case 0x0F:
            wasm__lower_return(t);
            t->is_dead = 1;
            break;
        case 0x10:
        case 0x12: {
            uint32_t callee = wasm__read_leb128_u32(&t->r);
            const wasm_func_t* func = &t->mod->funcs[callee];

            wasm__lower_call(t, func->is_import ? WASM__CALL_IMPORT : WASM__CALL_FUNC, callee, func->type_idx,
                             op == 0x12);
            break;
        }
        case 0x11:
        case 0x13: {
            uint32_t type_idx = wasm__read_leb128_u32(&t->r);

            wasm__lower_call(t, WASM__CALL_INDIRECT, wasm__read_leb128_u32(&t->r), type_idx, op == 0x13);
            break;
        }
        default: /* call_ref and return_call_ref */
            wasm__lower_call(t, WASM__CALL_REF, 0, wasm__read_leb128_u32(&t->r), op == 0x15);
            break;
    }
}

WASM_PRIVATE void wasm__lower_thread_jumps(wasm__lower_t* t) {
    const uint64_t br = wasm__op_word(WASM__OP_br);
    const uint64_t returns[5] = { wasm__op_word(WASM__OP_ret0), wasm__op_word(WASM__OP_ret_s),
                                  wasm__op_word(WASM__OP_ret_f64), wasm__op_word(WASM__OP_ret_f32),
                                  wasm__op_word(WASM__OP_retn) };
    uint32_t i;
    uint32_t j;

    if (t->failed || wasm__lower_plainly(t)) return;
    for (i = 0; i < t->num_branches; i += 2u) {
        uint32_t word = t->branches[i];
        uint32_t base = t->branches[i + 1u];
        uint32_t target = base + (uint32_t)(t->code[word] >> 32);
        uint32_t hops;

        if (target <= base) continue; /* a stop on a loop branch reports the mark at the loop's own start */
        for (hops = 0; hops < 8u && t->code[target] == br; hops++) target += (uint32_t)(t->code[target + 1u] >> 32);
        if (hops > 0) t->code[word] = wasm__lower_with_distance(t->code[word], base, target);
    }
    for (i = 0; i < t->num_catches; i++) {
        uint32_t* target = &t->catches[i].target;

        if (t->catches[i].kind == WASM__CATCH_DELEGATE) continue;
        for (j = 0; j < 8u && t->code[*target] == br; j++) *target += (uint32_t)(t->code[*target + 1u] >> 32);
    }
    for (i = 0; i < t->num_branches; i += 2u) {
        uint32_t base = t->branches[i + 1u];
        uint32_t target;

        if (t->code[base] != br) continue;
        target = base + (uint32_t)(t->code[base + 1u] >> 32);
        for (j = 0; j < 5u; j++) {
            if (t->code[target] != returns[j]) continue;
            t->code[base] = t->code[target];
            t->code[base + 1u] = t->code[target + 1u];
            break;
        }
    }
}
#undef WASM__MOVE_BLOCK
