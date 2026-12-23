#ifndef WASM_SRC_EXEC_LOWER_LOCALS_H
#define WASM_SRC_EXEC_LOWER_LOCALS_H

#include "lower.h"

/* What the body does with the local at a slot, and the operand its gets stand for. */
struct wasm__local_use_t {
    uint32_t num_sets;
    uint32_t num_gets;
    uint32_t first_set; /* index + 1 in local_sets of the first set not known to be behind the translation */
    uint32_t last_set;  /* index + 1 in local_sets */
    uint32_t arm;       /* number of the innermost block, or arm of one, open at the first set */
    uint32_t depth;     /* blocks open there */
    uint32_t last_get;  /* offset of the last get */
    uint32_t loop;      /* index + 1 in loop_ends of the outermost loop that holds it but not the first set, or 0 */
    uint8_t is_early;   /* a get may see a value that is not the first set's */
    uint8_t has_value_get; /* a get is not the base of an address */
    uint8_t is_forwarded;
    wasm__operand_t value; /* what gets stand for if is_forwarded, else its bits is what is known of the value */
};

/* Fills t->local_uses from the body, unless the frame is wide or the translation plain; returns 0 if out of memory. */
WASM_PRIVATE int wasm__lower_scan_locals(wasm__lower_t* t, uint32_t num_params);

/* Must run at a set of the local at slot to v, which is popped: returns whether the set needs no op since every get
 * of the local that sees it can stand for v. */
WASM_PRIVATE int wasm__lower_forward(wasm__lower_t* t, uint32_t slot, const wasm__operand_t* v);

#endif /* WASM_SRC_EXEC_LOWER_LOCALS_H */
