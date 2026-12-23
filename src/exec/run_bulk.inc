
/* Handlers of the table instructions, memory.init, and data.drop. */

#define WASM__TABLE ((wasm_table_t*)(uintptr_t)pc[2])
#define WASM__TABLE_GET(name, operand, value)                                          \
    WASM__OP(name) {                                                                   \
        const uint64_t w = pc[1], i = (operand);                                       \
        const wasm_table_t* table = WASM__TABLE;                                       \
        if (WASM__UNLIKELY(i >= table->size)) WASM__TRAP_OP(WASM_ERR_OUT_OF_BOUNDS);   \
        WASM__U(WASM__W0) = a = (value);                                               \
        WASM__NEXT(3);                                                                 \
    }
WASM__TABLE_GET(tget_func_s, WASM__U(WASM__W1), (uint32_t)(table->elems[i].of.funcref + 1u))
WASM__TABLE_GET(tget_func_a, a, (uint32_t)(table->elems[i].of.funcref + 1u))
WASM__TABLE_GET(tget_ref_s, WASM__U(WASM__W1), (uint64_t)table->elems[i].of.gc_ref)
WASM__TABLE_GET(tget_ref_a, a, (uint64_t)table->elems[i].of.gc_ref)
#undef WASM__TABLE_GET

WASM__OP(tset_slow) {
    const uint64_t w = pc[1];
    const wasm_table_t* table = WASM__TABLE;
    if (WASM__U(WASM__W0) >= table->size) WASM__TRAP_OP(WASM_ERR_OUT_OF_BOUNDS);
    table->elems[WASM__U(WASM__W0)] = wasm__value_from_slot(rt, table->reftype, &table->reftype_info, &fp[WASM__W1]);
    fa = 0;
    sa = 0;
    WASM__NEXT(3);
}
/* fast says whether ref, not null, can be stored as of.field = value with type kind. */
#define WASM__TABLE_SET(name, index, operand, fast, kind, field, value)                                       \
    WASM__OP(name) {                                                                                          \
        const uint64_t w = pc[1], i = (index), ref = (operand);                                               \
        const wasm_table_t* table = WASM__TABLE;                                                              \
        wasm_value_t* elem;                                                                                   \
        if (WASM__UNLIKELY(i >= table->size || ref == 0 || !(fast))) WASM__HAND_TO(tset_slow);                \
        elem = &table->elems[i];                                                                              \
        elem->type = (kind);                                                                                  \
        elem->of.field = (value);                                                                             \
        (void)w;                                                                                              \
        WASM__NEXT(3);                                                                                        \
    }
#define WASM__TABLE_SET3(name, fast, kind, field, value)                                                      \
    WASM__TABLE_SET(name##_ss, WASM__U(WASM__W0), WASM__U(WASM__W1), fast, kind, field, value)                \
    WASM__TABLE_SET(name##_as, a, WASM__U(WASM__W1), fast, kind, field, value)                                \
    WASM__TABLE_SET(name##_sa, WASM__U(WASM__W0), a, fast, kind, field, value)
WASM__TABLE_SET3(tset_func, 1, WASM_TYPE_FUNCREF, funcref, (uint32_t)ref - 1u)
WASM__TABLE_SET3(tset_any,
                 (ref & 1u) == 0 && (uintptr_t)ref - (uintptr_t)rt->gc_heap < (uintptr_t)rt->gc_heap_size,
                 ((const wasm_gc_header_t*)(uintptr_t)ref)->kind == WASM_GC_OBJ_ARRAY ? WASM_TYPE_ARRAYREF
                                                                                    : WASM_TYPE_STRUCTREF,
                 gc_ref, (uintptr_t)ref)
WASM__TABLE_SET3(tset_ref, 1, (wasm_valtype_t)WASM__W2, gc_ref, (uintptr_t)ref)
#undef WASM__TABLE_SET3
#undef WASM__TABLE_SET

WASM__OP(table_size) {
    const uint64_t w = pc[1];
    WASM__U(WASM__W0) = a = WASM__TABLE->size;
    WASM__NEXT(3);
}
#undef WASM__TABLE
WASM__C_OP(table_grow, wasm__run_table_grow, 3)
WASM__C_OP(table_fill, wasm__run_table_fill, 3)
WASM__C_OP(table_copy, wasm__run_table_copy, 4)
WASM__C_OP(table_init, wasm__run_table_init, 3)
WASM__C_OP(elem_drop, wasm__run_elem_drop, 2)
WASM__C_OP(memory_init, wasm__run_memory_init, 3)
WASM__C_OP(data_drop, wasm__run_data_drop, 2)
