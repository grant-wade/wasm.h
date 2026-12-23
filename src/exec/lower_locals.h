#ifndef WASM_SRC_EXEC_LOWER_LOCALS_H
#define WASM_SRC_EXEC_LOWER_LOCALS_H

#include "lower.h"

/* What the body does with the local at a slot, and the operand its gets stand for. */
struct wasm__local_use_t {
    uint32_t num_sets;
    uint32_t num_gets;
    uint32_t first_set; /* index + 1 in local_events, as the next three, of the first set the translation has yet to pass */
    uint32_t last_set;
    uint32_t first_get;
    uint32_t last_get;
    uint32_t arm;  /* reach of the first set */
    uint32_t loop; /* index + 1 in arms of the outermost loop that holds the last get but not the first set, or 0 */
    uint8_t is_early;      /* a get may see a value that is not the first set's */
    uint8_t has_value_get; /* a get is not the base of an address */
    uint8_t is_forwarded;
    uint32_t until;      /* if is_forwarded: index + 1 of the set of another local at which it takes its value, or 0 */
    uint32_t copies;     /* slot + 1 of the first local that takes its value at a set of this one, or 0 */
    uint32_t num_copies;
    uint32_t next_copy;  /* slot + 1 of the next one of the same local */
    wasm__operand_t value; /* what gets stand for if is_forwarded, else its bits is what is known of the value */
};

/* Fills t->local_uses from the body, unless the frame is wide or the translation plain; returns 0 if out of memory. */
WASM_PRIVATE int wasm__lower_scan_locals(wasm__lower_t* t, uint32_t num_params);

/* Must run at a set of the local at slot to v, which is popped: returns whether the set needs no op since every get
 * of the local that sees it can stand for v. */
WASM_PRIVATE int wasm__lower_forward(wasm__lower_t* t, uint32_t slot, const wasm__operand_t* v);

/* Must run at a set of the local at slot to v, before anything writes it: gives the locals that stand for it up to here
 * their values. Returns whether it also did the set. */
WASM_PRIVATE int wasm__lower_end_copies(wasm__lower_t* t, uint32_t slot, const wasm__operand_t* v);

/* Returns whether every get of the local at slot sees its only set. */
WASM_PRIVATE int wasm__lower_is_set_once(const wasm__lower_t* t, uint32_t slot);

#endif /* WASM_SRC_EXEC_LOWER_LOCALS_H */
