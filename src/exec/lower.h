#ifndef WASM_SRC_EXEC_LOWER_H
#define WASM_SRC_EXEC_LOWER_H

#include "../internal/config.h"

#include "ops.h"
#include "translate.h"
#include "../instructions.h"
#include "../reader.h"

#define WASM__NO_SLOT UINT32_MAX

/* What an operand stands for until an op needs it in its own slot; the kinds after WASM__E_CONST are values no op
 * has computed yet. */
enum {
    WASM__E_TEMP,   /* its own slot */
    WASM__E_LOCAL,  /* the local at slot */
    WASM__E_CONST,  /* imm */
    WASM__E_OFFSET, /* slot + imm */
    WASM__E_SHIFTED, /* slot, also in index, shifted or rotated by scale; imm is a WASM__SHIFT_* */
    WASM__E_SCALED,  /* index * scale + imm */
    WASM__E_INDEXED /* slot + index * scale + imm */
};

enum { WASM__SHIFT_LEFT, WASM__SHIFT_RIGHT, WASM__SHIFT_ROTATE };

/* An operand stack entry. */
typedef struct wasm__operand_t {
    uint8_t kind;
    uint8_t dirty; /* an i32 whose slot may have upper bits set */
    uint8_t is_64; /* width of a pending addition or multiplication */
    uint8_t bits;  /* if nonzero, the value is below 1 << bits */
    uint16_t scale;
    uint8_t slots; /* slots it occupies */
    uint32_t home; /* its own slot */
    uint32_t slot;
    uint32_t index; /* slot of the index */
    uint64_t imm;   /* constant bits, or a sign-extended 32-bit addend */
} wasm__operand_t;

/* A comparison of the local at slot x with the one at slot y, or if is_imm the immediate y. */
typedef struct wasm__loop_test_t {
    uint8_t is_known; /* the rest is set */
    uint8_t is_64;
    uint8_t is_imm;
    uint8_t cmp; /* in the order of ops.h's list */
    uint32_t x;
    uint32_t y;
} wasm__loop_test_t;

/* An open block. */
typedef struct wasm__block_t {
    uint8_t opcode;           /* 0 for the function body */
    uint32_t height;          /* operands below its parameters */
    uint32_t num_params;
    uint32_t num_results;
    const wasm_valtype_t* params;
    const wasm_valtype_t* results; /* NULL if inline_result is the only one */
    wasm_valtype_t inline_result;
    uint32_t start;      /* loop: word index of the body */
    uint32_t counter;    /* loop: slot + 1 of the local the two-word op it starts with loads into the accumulator, or 0 */
    wasm__loop_test_t leave; /* loop: when the two-word branch it starts with is taken */
    uint32_t fixups;     /* index + 1 of the first fixup to its end */
    uint32_t if_fixup;   /* index + 1 of the fixup to its else body */
    uint32_t init_mark;  /* locals initialized when it opened */
    uint32_t table_mark; /* the br_table that last branched to it, and the word index of the jump it made */
    uint32_t table_jump;
    uint32_t cont_type;     /* type index of the continuation its label passes last, or UINT32_MAX */
    uint32_t landings;      /* index + 1 of the first clause in catches that lands at its label, linked by target */
    uint32_t delegates;     /* index + 1 of the first delegate in catches to it, linked by target */
    uint32_t catch_depth;   /* legacy catch clauses open around it */
    uint32_t in_catch;      /* legacy try: 1 while a catch clause of its own is open */
    uint32_t clause;        /* legacy try: index + 1 in catches of that clause */
    uint32_t body_end;      /* legacy try: word index after its body, once in_catch */
    uint32_t delegate_to;   /* legacy try: index + 1 of the block it delegates to */
    const uint8_t* clauses; /* try_table: the count of its clauses in the bytecode */
} wasm__block_t;

/* A branch distance to fill in: word's upper half receives target - base. */
typedef struct wasm__fixup_t {
    uint32_t word;
    uint32_t base;
    uint32_t next;
} wasm__fixup_t;

/* The accumulator that also holds an op's result; a v128 is only in its slots. */
typedef enum { WASM__ACC_INT, WASM__ACC_F64, WASM__ACC_F32, WASM__ACC_V128 } wasm__acc_class_t;

/* The slot each accumulator mirrors, or WASM__NO_SLOT. */
typedef struct wasm__accs_t {
    uint32_t i;
    uint32_t f64;
    uint32_t f32;
    uint32_t v128; /* the first of two */
} wasm__accs_t;

enum {
    WASM__LAST_NONE,
    WASM__LAST_OTHER,
    WASM__LAST_MOV,
    WASM__LAST_MOV2,
    WASM__LAST_CONST,
    WASM__LAST_INT_CMP,
    WASM__LAST_FLT_CMP,
    WASM__LAST_AND,
    WASM__LAST_ADD,
    WASM__LAST_GLOBAL,
    WASM__LAST_GLOBAL_SUM, /* of a global and a constant */
    WASM__LAST_SET_GLOBAL, /* to x, a slot with or without an addend */
    WASM__LAST_V128_CONST,
    WASM__LAST_REF_TEST /* of x, as ref says */
};

/* A cast's test of a reference, in the terms of ops_gc.h. */
typedef struct wasm__ref_test_t {
    uint32_t kind; /* a WASM__TEST_* */
    uint32_t spec; /* depth and flags */
    uint64_t what; /* type index, or for WASM__TEST_OTHER the next word of the op */
    uint32_t desc; /* WASM__TEST_DESC: slot of the descriptor */
} wasm__ref_test_t;

typedef struct wasm__local_use_t wasm__local_use_t;

/* A set or get of a local. */
typedef struct wasm__local_event_t {
    uint32_t at;
    uint32_t next;    /* index + 1 of the next one of its kind and local, or 0 */
    uint32_t arm;     /* the innermost arm it is in */
    uint32_t reach;   /* of a set: the outermost arm whose rest runs after it only */
    uint32_t step_of; /* of a set to a local plus a small constant: the slot of that local, else WASM__NO_SLOT */
} wasm__local_event_t;

/* The body, a block, or one of the parts else and catch split a block into. */
typedef struct wasm__arm_t {
    uint64_t exits; /* bit n: control may go on from it at the label of the block at depth n, or run off the end of that */
    uint32_t depth;
    uint32_t start;   /* offset of the instruction that starts it */
    uint32_t end;     /* offset of the instruction that ends it */
    uint32_t counter; /* of a loop: slot + 1 of the local stepped and compared by the last branch to it that does so, or 0 */
    int is_block;     /* it is all of a block or the body */
} wasm__arm_t;

/* The op just emitted, while no label follows it, for a later one to absorb. */
typedef struct wasm__last_op_t {
    uint32_t kind;
    uint32_t at;
    uint32_t dst;
    wasm__acc_class_t cls;
    wasm__accs_t before; /* the accumulators before it */
    uint32_t marks;      /* entries in offsets before it */
    uint32_t cmp;        /* comparison, in the order of ops.h's list */
    int is_64;
    wasm__operand_t x;
    wasm__operand_t y;
    wasm__ref_test_t ref;
} wasm__last_op_t;

/* A load of memory 0 just emitted, in two words, from slot + addend, wrapping, + offset. */
typedef struct wasm__last_load_t {
    wasm__last_op_t op;    /* kind is WASM__LAST_NONE if there is none */
    uint32_t instruction;  /* its bytecode offset */
    uint32_t load;         /* position in ops.h's list */
    uint32_t slot;
    uint32_t addend;
    uint32_t offset;
} wasm__last_load_t;

/* State of the translation of one function body. Slot numbers in it count locals, then operands; an op's fields
 * hold them as wasm__lower_use and wasm__lower_dst return them. */
typedef struct wasm__lower_t {
    const wasm_allocator_t* allocator;
    wasm_module_t* mod;
    wasm_func_t* func;
    const wasm__body_info_t* info;
    wasm__reader_t r;
    uint32_t at; /* bytecode offset of the instruction being translated */
    uint64_t* code;
    uint32_t len;
    uint32_t code_cap;
    uint32_t* offsets; /* as op_offsets in wasm_func_t */
    uint32_t num_offsets;
    uint32_t offsets_cap;
    wasm__reloc_t* relocs;
    uint32_t num_relocs;
    uint32_t relocs_cap;
    wasm__operand_t* stack;
    uint32_t sp;
    uint32_t settled; /* no entry below it names a slot other than its own */
    wasm__block_t* blocks;
    uint32_t num_blocks;
    wasm__fixup_t* fixups;
    uint32_t num_fixups;
    uint32_t fixups_cap;
    uint32_t* branches; /* word and base of each branch distance */
    uint32_t num_branches;
    uint32_t branches_cap;
    wasm__catch_t* catches; /* as in wasm_func_t */
    uint32_t num_catches;
    uint32_t catches_cap;
    uint32_t* local_slots; /* slot of each local, or NULL if they are the same */
    uint32_t num_local_slots;
    wasm__local_use_t* local_uses; /* by slot, or NULL if no local is forwarded */
    wasm__local_event_t* local_events; /* by offset */
    uint32_t num_local_events;
    uint32_t local_events_cap;
    wasm__arm_t* arms; /* by offset */
    uint32_t num_arms;
    uint32_t arms_cap;
    uint32_t arm_cursor; /* index of the first arm, not counting the body, not known to start before the translation */
    uint8_t* init;      /* whether each local has been set on every path to here */
    uint32_t* init_log; /* locals in the order they were set */
    uint32_t num_init;
    uint32_t zero_start; /* local slots a call zeroes */
    uint32_t zero_end;
    uint32_t num_tables; /* br_tables translated */
    uint32_t map_cursor; /* first of info's stack maps after at */
    uint32_t charge;     /* word with the cost of the basic block so far, or WASM__NO_SLOT if none is open */
    uint32_t gap;        /* first of the low slots a wide frame reserves, or WASM__NO_SLOT if the frame is not wide */
    uint32_t put_from;   /* wide frames: the slot wasm__lower_def moves the result to, or WASM__NO_SLOT */
    wasm__accs_t acc;
    wasm__last_op_t last;
    wasm__last_op_t add; /* the last op of kind WASM__LAST_ADD */
    wasm__last_load_t load;
    int is_metered;     /* emit charges */
    int mem_64;         /* memory 0 has 64-bit addresses */
    uint64_t mem_bytes; /* its declared minimum size */
    int is_dead;        /* the code up to the next else or end of the innermost block cannot run */
    int is_done;
    int failed;           /* out of memory */
} wasm__lower_t;

/* Returns whether to compute every operand into its own slot at once and leave out accumulators, fused ops, known bits,
 * and jump threading. */
WASM_INLINE int wasm__lower_plainly(const wasm__lower_t* t) {
#ifdef WASM_PLAIN_TRANSLATION
    return t->mod->rt->translates_plainly;
#else
    (void)t;
    return 0;
#endif
}

/* Translates the body of t->func, of type type; the caller sets t's allocator, mod, func, info, is_metered, mem_64, and
 * mem_bytes, and the rest is zero. */
WASM_PRIVATE wasm_error_t wasm__lower_body(wasm__lower_t* t, const wasm_functype_t* type);

/* Grows *buf to hold need elements of size bytes; returns 0, with t failed, if out of memory. */
WASM_PRIVATE int wasm__lower_reserve(wasm__lower_t* t, void** buf, uint32_t* cap, uint32_t need, size_t size);

WASM_PRIVATE uint64_t wasm__lower_pack(uint32_t w0, uint32_t w1, uint32_t upper);

WASM_PRIVATE uint64_t wasm__lower_pack4(uint32_t w0, uint32_t w1, uint32_t w2, uint32_t w3);

WASM_PRIVATE void wasm__lower_word(wasm__lower_t* t, uint64_t word);

/* Appends a word that points at what index names; kind is a WASM__RELOC_*. */
WASM_PRIVATE void wasm__lower_reloc(wasm__lower_t* t, uint32_t kind, uint32_t index);

/* Appends op and its operand word. */
WASM_PRIVATE void wasm__lower_op(wasm__lower_t* t, uint32_t op, uint64_t operands);

/* As wasm__lower_op, for an op that can trap, call, or stop: it maps to the instruction being translated. */
WASM_PRIVATE void wasm__lower_trap_op(wasm__lower_t* t, uint32_t op, uint64_t operands);

/* Returns where slot is in the frame, which may be past what an op's field can name. */
WASM_PRIVATE uint32_t wasm__lower_position(const wasm__lower_t* t, uint32_t slot);

/* Returns the field naming slot, an operand of the next op. Operands of one op need distinct k below 3. */
WASM_PRIVATE uint32_t wasm__lower_use(wasm__lower_t* t, uint32_t slot, uint32_t k);

/* As wasm__lower_use, for a v128 in slot and the one after it. */
WASM_PRIVATE uint32_t wasm__lower_use_v128(wasm__lower_t* t, uint32_t slot, uint32_t k);

/* Returns the field naming slot, the result of the next op, which wasm__lower_def must follow. In a wide frame it
 * may name the same slots as operand 0, so a handler reads its operands before it writes its result. */
WASM_PRIVATE uint32_t wasm__lower_dst(wasm__lower_t* t, uint32_t slot);

/* Records that the op just emitted, with all of its words, wrote slot and the accumulator of class cls. */
WASM_PRIVATE void wasm__lower_def(wasm__lower_t* t, uint32_t slot, wasm__acc_class_t cls);

/* Sets what a later op may absorb the op wasm__lower_def recorded as; returns 0 if nothing may. */
WASM_PRIVATE int wasm__lower_set_last(wasm__lower_t* t, uint32_t kind);

/* Returns whether t->load is the last op and gives the base of e, a WASM__E_INDEXED with addresses' width, and no more. */
WASM_PRIVATE int wasm__lower_loads_base(const wasm__lower_t* t, const wasm__operand_t* e);

/* Drops t->load, which must be the last op, and emits op with operands and the address of the load in the next word, as
 * the instruction that loaded. */
WASM_PRIVATE void wasm__lower_replace_load(wasm__lower_t* t, uint32_t op, uint64_t operands);

/* Drops the op t->last describes, which must be the last one. */
WASM_PRIVATE void wasm__lower_undo(wasm__lower_t* t);

/* Must run where control can arrive from elsewhere and after ops that leave the accumulators undefined. */
WASM_PRIVATE void wasm__lower_forget(wasm__lower_t* t);

/* Must run after ops that call out without leaving the float accumulators intact. */
WASM_PRIVATE void wasm__lower_forget_floats(wasm__lower_t* t);

/* Must run where control can arrive from elsewhere, after ops that may continue elsewhere, and after calls: the
 * instructions that follow are charged for on their own. */
WASM_PRIVATE void wasm__lower_end_charge(wasm__lower_t* t);

/* Adds units to what the basic block costs if the code is metered. */
WASM_PRIVATE void wasm__lower_charge_more(wasm__lower_t* t, uint64_t units);

/* Must run before the operands of an instruction that can collect or stop are popped: moves every operand into its
 * own slot if the collector traces any. */
WASM_PRIVATE void wasm__lower_settle_refs(wasm__lower_t* t);

/* Emits op, a WASM__C_OP, for the top count operands: its operand word holds their first slot, where its results go too,
 * and imm in the upper half. The op's further words and wasm__lower_c_results must follow. */
WASM_PRIVATE void wasm__lower_c_op(wasm__lower_t* t, uint32_t op, uint32_t count, uint32_t imm);

/* Replaces the top count operands with the results of the op wasm__lower_c_op emitted. */
WASM_PRIVATE void wasm__lower_c_results(wasm__lower_t* t, uint32_t count, const wasm_valtype_t* types,
                                        uint32_t num_results);

/* Maps the next op to bytecode offset offset. */
WASM_PRIVATE void wasm__lower_mark(wasm__lower_t* t, uint32_t offset);

/* Returns the slot the next operand pushed will have. */
WASM_PRIVATE uint32_t wasm__lower_next_home(const wasm__lower_t* t);

/* Must run before a push whose slot anything may write: the entry below may still read that slot. */
WASM_PRIVATE void wasm__lower_guard(wasm__lower_t* t);

WASM_PRIVATE wasm__operand_t wasm__lower_pop(wasm__lower_t* t);

/* Pushes e, whose home is set to the next slot. May emit ops that settle operands. */
WASM_PRIVATE void wasm__lower_push(wasm__lower_t* t, wasm__operand_t e);

/* Pushes a value that is in its own slot. */
WASM_PRIVATE void wasm__lower_push_temp(wasm__lower_t* t);

/* Pushes a v128 that is in its own slots. */
WASM_PRIVATE void wasm__lower_push_v128(wasm__lower_t* t);

WASM_PRIVATE void wasm__lower_push_const(wasm__lower_t* t, uint64_t bits);

/* Pushes values of types that are in their own slots. */
WASM_PRIVATE void wasm__lower_push_types(wasm__lower_t* t, const wasm_valtype_t* types, uint32_t count);

/* Emits the ops that leave e in slot dst. */
WASM_PRIVATE void wasm__lower_put(wasm__lower_t* t, const wasm__operand_t* e, uint32_t dst);

/* Moves e into its own slot. */
WASM_PRIVATE void wasm__lower_settle(wasm__lower_t* t, wasm__operand_t* e);

/* Moves the top count operands into their own slots. */
WASM_PRIVATE void wasm__lower_settle_top(wasm__lower_t* t, uint32_t count);

/* Moves every operand that names another slot into its own. */
WASM_PRIVATE void wasm__lower_settle_all(wasm__lower_t* t);

/* Returns a slot that holds e; an i32 there may have upper bits set. */
WASM_PRIVATE uint32_t wasm__lower_slot(wasm__lower_t* t, wasm__operand_t* e);

/* As wasm__lower_slot, with the upper bits of an i32 clear. */
WASM_PRIVATE uint32_t wasm__lower_clean_slot(wasm__lower_t* t, wasm__operand_t* e);

/* Returns whether e, not yet computed or in a slot, reads slot. */
WASM_PRIVATE int wasm__lower_reads(const wasm__operand_t* e, uint32_t slot);

/* Returns the _ss, _as, or _sa variant for operands in slots x and y. */
WASM_PRIVATE uint32_t wasm__lower_variant(uint32_t acc, uint32_t x, uint32_t y);

WASM_PRIVATE int wasm__lower_fits32(uint64_t v);

WASM_PRIVATE int wasm__lower_fits16(int64_t v);


#endif /* WASM_SRC_EXEC_LOWER_H */
