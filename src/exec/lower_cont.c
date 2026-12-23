#include "lower_cont.h"
#include "lower_control.h"
#include "../module.h"
#include "../types/canonical.h"

#if WASM_REGISTER_VM

static const wasm_functype_t* wasm__lower_cont_type(const wasm__lower_t* t, uint32_t type_idx) {
    return wasm__module_functype(t->mod, t->mod->types[type_idx].of.cont.func_type);
}

static const wasm_functype_t* wasm__lower_tag_type(const wasm__lower_t* t, uint32_t tag) {
    return wasm__module_functype(t->mod, t->mod->tags[tag].type_idx);
}

/* Emits the count handlers at t's reader of the resume just emitted. */
static void wasm__lower_handlers(wasm__lower_t* t, uint32_t count) {
    uint32_t at = t->last.at;
    uint32_t i;

    for (i = 0; i < count && !t->failed; i++) {
        uint8_t is_switch = wasm__read_u8(&t->r);
        uint32_t tag = wasm__read_leb128_u32(&t->r);

        wasm__lower_word(t, (uint64_t)tag | ((uint64_t)is_switch << 32));
        if (is_switch) {
            wasm__lower_word(t, 0);
            wasm__lower_word(t, 0);
        } else {
            wasm__block_t* label = &t->blocks[t->num_blocks - 1u - wasm__read_leb128_u32(&t->r)];

            wasm__lower_word(t, (uint64_t)label->cont_type | ((uint64_t)label->catch_depth << 32));
            wasm__lower_word(t, wasm__lower_position(t, wasm__lower_label_home(t, label)));
            if (!t->failed) wasm__lower_aim(t, label, t->len - 1u, at);
        }
    }
}

/* Translates a resume of a continuation of type type that takes count operands below it, on slots slots. */
static void wasm__lower_resume(wasm__lower_t* t, uint32_t op, const wasm_functype_t* type, uint32_t count,
                               uint32_t slots, uint32_t tag) {
    uint32_t num_handlers = wasm__read_leb128_u32(&t->r);

    wasm__lower_c_op(t, op, count + 1u, slots);
    wasm__lower_word(t, (uint64_t)num_handlers | ((uint64_t)tag << 32));
    wasm__lower_handlers(t, num_handlers);
    wasm__lower_c_results(t, count + 1u, type->results, type->num_results);
    wasm__lower_end_charge(t);
}

WASM_PRIVATE void wasm__lower_cont(wasm__lower_t* t, uint8_t op) {
    uint32_t index = wasm__read_leb128_u32(&t->r);
    const wasm_functype_t* type = op == 0xE2 ? wasm__lower_tag_type(t, index) : wasm__lower_cont_type(t, index);
    static const wasm_valtype_t cont = WASM_TYPE_CONTREF;

    switch (op) {
        case 0xE0:
            wasm__lower_c_op(t, WASM__R_cont_new, 1, index);
            wasm__lower_c_results(t, 1, &cont, 1);
            break;
        case 0xE1: {
            uint32_t bound_index = wasm__read_leb128_u32(&t->r);
            uint32_t count = type->num_params - wasm__lower_cont_type(t, bound_index)->num_params;

            wasm__lower_c_op(t, WASM__R_cont_bind, count + 1u, wasm__valtypes_slots(type->params, count));
            wasm__lower_word(t, bound_index);
            wasm__lower_c_results(t, count + 1u, &cont, 1);
            break;
        }
        case 0xE2:
            wasm__lower_c_op(t, WASM__R_suspend, type->num_params, index);
            wasm__lower_word(t, wasm__valtypes_slots(type->params, type->num_params));
            wasm__lower_c_results(t, type->num_params, type->results, type->num_results);
            wasm__lower_end_charge(t);
            break;
        case 0xE3:
            wasm__lower_resume(t, WASM__R_resume, type, type->num_params,
                               wasm__valtypes_slots(type->params, type->num_params), 0);
            break;
        case 0xE4: {
            uint32_t tag = wasm__read_leb128_u32(&t->r);
            const wasm_functype_t* payload = wasm__lower_tag_type(t, tag);

            wasm__lower_resume(t, WASM__R_resume_throw, type, payload->num_params,
                               wasm__valtypes_slots(payload->params, payload->num_params), tag);
            break;
        }
        case 0xE5:
            wasm__lower_resume(t, WASM__R_resume_throw_ref, type, 1, 1, 0);
            break;
        default: {
            uint32_t tag = wasm__read_leb128_u32(&t->r);
            uint32_t count = type->num_params - 1u;
            uint32_t passed = type->param_reftypes[count].type_index;
            const wasm_functype_t* next = wasm__lower_cont_type(t, passed);

            wasm__lower_c_op(t, WASM__R_cont_switch, count + 1u, wasm__valtypes_slots(type->params, count));
            wasm__lower_word(t, (uint64_t)passed | ((uint64_t)tag << 32));
            wasm__lower_c_results(t, count + 1u, next->params, next->num_params);
            wasm__lower_end_charge(t);
            break;
        }
    }
}
#endif /* WASM_REGISTER_VM */
