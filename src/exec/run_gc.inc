
/* Handlers of the struct, array, i31, cast, and reference instructions. */

#define WASM__OBJECT(ref) ((uint8_t*)(uintptr_t)(ref))
#define WASM__NON_NULL(ref) \
    if (WASM__UNLIKELY((ref) == 0)) WASM__TRAP_OP(WASM_ERR_TRAP)
#ifndef NDEBUG
/* Aborts unless ref is an object of kind with at least end bytes. */
#define WASM__CHECK_OBJECT(ref, k, end)                                                                     \
    do {                                                                                                    \
        const wasm_gc_header_t* checked_ = (const wasm_gc_header_t*)(uintptr_t)(ref);                       \
        if (!wasm__gc_ptr_in_heap(rt, checked_) || checked_->kind != (k) || checked_->object_size < (end)) \
            wasm__run_bad_object(checked_);                                                                 \
    } while (0)
#else
#define WASM__CHECK_OBJECT(ref, k, end) ((void)0)
#endif

#define WASM__STRUCT_GET_OP(name, operand, T, c, v)                              \
    WASM__OP(name) {                                                             \
        const uint64_t w = pc[1], ref = (operand);                               \
        T v_;                                                                    \
        WASM__NON_NULL(ref);                                                     \
        WASM__CHECK_OBJECT(ref, WASM_GC_OBJ_STRUCT, WASM__WU + sizeof(v_));      \
        memcpy(&v_, WASM__OBJECT(ref) + WASM__WU, sizeof(v_));                   \
        WASM__SET_##c(WASM__W0, v);                                              \
        WASM__NEXT(2);                                                           \
    }
#define WASM__STRUCT_GET(n, T, c, v)                                \
    WASM__STRUCT_GET_OP(sget_##n##_s, WASM__U(WASM__W1), T, c, v)   \
    WASM__STRUCT_GET_OP(sget_##n##_a, a, T, c, v)
WASM__R_FIELD_GETS(WASM__STRUCT_GET)
#undef WASM__STRUCT_GET
#undef WASM__STRUCT_GET_OP
WASM__OP(sget_v) {
    const uint64_t w = pc[1], ref = WASM__U(WASM__W1);
    WASM__NON_NULL(ref);
    WASM__CHECK_OBJECT(ref, WASM_GC_OBJ_STRUCT, WASM__WU + 16u);
    wasm__slot_set_v128(&fp[WASM__W0], WASM__OBJECT(ref) + WASM__WU);
    WASM__NEXT(2);
}

#define WASM__STRUCT_SET_OP(name, operand, T, value)                             \
    WASM__OP(name) {                                                             \
        const uint64_t w = pc[1], ref = (operand);                               \
        const T v_ = (T)(value);                                                 \
        WASM__NON_NULL(ref);                                                     \
        WASM__CHECK_OBJECT(ref, WASM_GC_OBJ_STRUCT, WASM__WU + sizeof(v_));      \
        memcpy(WASM__OBJECT(ref) + WASM__WU, &v_, sizeof(v_));                   \
        WASM__NEXT(2);                                                           \
    }
#define WASM__STRUCT_SET(n, T)                                                                   \
    WASM__STRUCT_SET_OP(sset_##n##_ss, WASM__U(WASM__W0), T, WASM__U(WASM__W1))                  \
    WASM__STRUCT_SET_OP(sset_##n##_as, a, T, WASM__U(WASM__W1))                                  \
    WASM__STRUCT_SET_OP(sset_##n##_sa, WASM__U(WASM__W0), T, a)                                  \
    WASM__STRUCT_SET_OP(sset_##n##_si, WASM__U(WASM__W0), T, (int64_t)(int16_t)WASM__W1)         \
    WASM__STRUCT_SET_OP(sset_##n##_ai, a, T, (int64_t)(int16_t)WASM__W1)
WASM__R_FIELD_SETS(WASM__STRUCT_SET)
#undef WASM__STRUCT_SET
#undef WASM__STRUCT_SET_OP
#define WASM__STRUCT_SETF(name, operand, acc)                                    \
    WASM__OP(name) {                                                             \
        const uint64_t w = pc[1], ref = (operand);                               \
        WASM__NON_NULL(ref);                                                     \
        WASM__CHECK_OBJECT(ref, WASM_GC_OBJ_STRUCT, WASM__WU + sizeof(acc));     \
        memcpy(WASM__OBJECT(ref) + WASM__WU, &acc, sizeof(acc));                 \
        WASM__NEXT(2);                                                           \
    }
WASM__STRUCT_SETF(sset_f32_s, WASM__U(WASM__W0), sa)
WASM__STRUCT_SETF(sset_f32_a, a, sa)
WASM__STRUCT_SETF(sset_f64_s, WASM__U(WASM__W0), fa)
WASM__STRUCT_SETF(sset_f64_a, a, fa)
#undef WASM__STRUCT_SETF
WASM__OP(sset_v) {
    const uint64_t w = pc[1], ref = WASM__U(WASM__W0);
    WASM__NON_NULL(ref);
    WASM__CHECK_OBJECT(ref, WASM_GC_OBJ_STRUCT, WASM__WU + 16u);
    wasm__slot_v128(&fp[WASM__W1], WASM__OBJECT(ref) + WASM__WU);
    WASM__NEXT(2);
}

/* Offset of the elements of an array whose elements have size bytes. */
#define WASM__ELEMS_AT(size) \
    ((WASM__GC_ARRAY_HEADER_SIZE + ((size) < 8u ? (size) : 8u) - 1u) & ~(((size) < 8u ? (size_t)(size) : (size_t)8u) - 1u))
/* Sets p to the address of element i, of size bytes, of the array ref. */
#define WASM__ELEM(size)                                                                                     \
    uint8_t* p = WASM__OBJECT(ref);                                                                          \
    if (WASM__UNLIKELY(!p)) WASM__TRAP_OP((int32_t)i < 0 ? WASM_ERR_OUT_OF_BOUNDS : WASM_ERR_TRAP);          \
    WASM__CHECK_OBJECT(ref, WASM_GC_OBJ_ARRAY, WASM__ELEMS_AT(size) + (size_t)((wasm_gc_array_t*)(void*)p)->length * (size)); \
    if (WASM__UNLIKELY(i >= ((wasm_gc_array_t*)(void*)p)->length)) WASM__TRAP_OP(WASM_ERR_OUT_OF_BOUNDS);    \
    p += WASM__ELEMS_AT(size) + (size_t)i * (size)
#define WASM__ARRAY_GET_OP(name, operand, index, T, c, v) \
    WASM__OP(name) {                                      \
        const uint64_t w = pc[1], ref = (operand);        \
        const uint32_t i = (uint32_t)(index);             \
        T v_;                                             \
        WASM__ELEM(sizeof(v_));                           \
        memcpy(&v_, p, sizeof(v_));                       \
        WASM__SET_##c(WASM__W0, v);                       \
        WASM__NEXT(2);                                    \
    }
#define WASM__ARRAY_GET(n, T, c, v)                                                   \
    WASM__ARRAY_GET_OP(aget_##n##_ss, WASM__U(WASM__W1), WASM__U(WASM__W2), T, c, v)  \
    WASM__ARRAY_GET_OP(aget_##n##_as, a, WASM__U(WASM__W2), T, c, v)                  \
    WASM__ARRAY_GET_OP(aget_##n##_sa, WASM__U(WASM__W1), a, T, c, v)                  \
    WASM__ARRAY_GET_OP(aget_##n##_si, WASM__U(WASM__W1), WASM__WU, T, c, v)           \
    WASM__ARRAY_GET_OP(aget_##n##_ai, a, WASM__WU, T, c, v)
WASM__R_FIELD_GETS(WASM__ARRAY_GET)
#undef WASM__ARRAY_GET
#undef WASM__ARRAY_GET_OP
WASM__OP(aget_v) {
    const uint64_t w = pc[1], ref = WASM__U(WASM__W1);
    const uint32_t i = (uint32_t)WASM__U(WASM__W2);
    WASM__ELEM(16u);
    wasm__slot_set_v128(&fp[WASM__W0], p);
    WASM__NEXT(2);
}

#define WASM__ARRAY_SET_OP(name, operand, index, T, value) \
    WASM__OP(name) {                                       \
        const uint64_t w = pc[1], ref = (operand);         \
        const uint32_t i = (uint32_t)(index);              \
        const T v_ = (T)(value);                           \
        WASM__ELEM(sizeof(v_));                            \
        memcpy(p, &v_, sizeof(v_));                        \
        WASM__NEXT(2);                                     \
    }
#define WASM__ARRAY_SET(n, T)                                                                             \
    WASM__ARRAY_SET_OP(aset_##n##_sss, WASM__U(WASM__W0), WASM__U(WASM__W1), T, WASM__U(WASM__W2))        \
    WASM__ARRAY_SET_OP(aset_##n##_ass, a, WASM__U(WASM__W1), T, WASM__U(WASM__W2))                        \
    WASM__ARRAY_SET_OP(aset_##n##_sas, WASM__U(WASM__W0), a, T, WASM__U(WASM__W2))                        \
    WASM__ARRAY_SET_OP(aset_##n##_ssa, WASM__U(WASM__W0), WASM__U(WASM__W1), T, a)                        \
    WASM__ARRAY_SET_OP(aset_##n##_ssi, WASM__U(WASM__W0), WASM__U(WASM__W1), T, WASM__WI)                 \
    WASM__ARRAY_SET_OP(aset_##n##_asi, a, WASM__U(WASM__W1), T, WASM__WI)                                 \
    WASM__ARRAY_SET_OP(aset_##n##_sai, WASM__U(WASM__W0), a, T, WASM__WI)
WASM__R_FIELD_SETS(WASM__ARRAY_SET)
#undef WASM__ARRAY_SET
#undef WASM__ARRAY_SET_OP
#define WASM__ARRAY_SETF_OP(name, operand, index, acc) \
    WASM__OP(name) {                                   \
        const uint64_t w = pc[1], ref = (operand);     \
        const uint32_t i = (uint32_t)(index);          \
        WASM__ELEM(sizeof(acc));                       \
        memcpy(p, &acc, sizeof(acc));                  \
        WASM__NEXT(2);                                 \
    }
#define WASM__ARRAY_SETF(n, acc)                                                        \
    WASM__ARRAY_SETF_OP(aset_##n##_ss, WASM__U(WASM__W0), WASM__U(WASM__W1), acc)       \
    WASM__ARRAY_SETF_OP(aset_##n##_as, a, WASM__U(WASM__W1), acc)                       \
    WASM__ARRAY_SETF_OP(aset_##n##_sa, WASM__U(WASM__W0), a, acc)
WASM__ARRAY_SETF(f32, sa)
WASM__ARRAY_SETF(f64, fa)
#undef WASM__ARRAY_SETF
#undef WASM__ARRAY_SETF_OP
WASM__OP(aset_v) {
    const uint64_t w = pc[1], ref = WASM__U(WASM__W0);
    const uint32_t i = (uint32_t)WASM__U(WASM__W1);
    WASM__ELEM(16u);
    wasm__slot_v128(&fp[WASM__W2], p);
    WASM__NEXT(2);
}
#undef WASM__ELEM
#undef WASM__ELEMS_AT

#define WASM__REF_UNARY(name, operand, test, value)    \
    WASM__OP(name) {                                   \
        const uint64_t w = pc[1], ref = (operand);     \
        test;                                          \
        WASM__U(WASM__W0) = a = (value);               \
        WASM__NEXT(2);                                 \
    }
#define WASM__REF_UNARY2(name, test, value)                          \
    WASM__REF_UNARY(name##_s, WASM__U(WASM__W1), test, value)        \
    WASM__REF_UNARY(name##_a, a, test, value)
WASM__REF_UNARY2(array_len, WASM__NON_NULL(ref), ((const wasm_gc_array_t*)(uintptr_t)ref)->length)
WASM__REF_UNARY2(ref_i31, (void)0, (uint32_t)(ref << 1) | 1u)
WASM__REF_UNARY2(i31_get_s, WASM__NON_NULL(ref), (uint32_t)((int32_t)(uint32_t)ref >> 1))
WASM__REF_UNARY2(i31_get_u, WASM__NON_NULL(ref), (uint32_t)ref >> 1)
#define WASM__NON_NULL_REF()                  \
    if (WASM__UNLIKELY(ref == 0)) {           \
        wasm__run_null_reference(rt);         \
        WASM__TRAP_OP(WASM_ERR_TRAP);         \
    }
WASM__REF_UNARY2(nonnull, WASM__NON_NULL_REF(), ref)
#undef WASM__REF_UNARY2
#undef WASM__REF_UNARY
WASM__OP(get_desc) {
    const uint64_t w = pc[1], ref = WASM__U(WASM__W1);
    WASM__NON_NULL_REF();
    WASM__U(WASM__W0) = a = (uint64_t)(uintptr_t)*wasm__gc_descriptor_slot((wasm_gc_header_t*)(uintptr_t)ref);
    fa = 0;
    sa = 0;
    WASM__NEXT(2);
}
#undef WASM__NON_NULL_REF

#define WASM__HAS_TYPE(depth) \
    (((const wasm_gc_header_t*)(uintptr_t)ref)->type->ids[(depth) & (WASM__TYPE_IDS - 1u)] == (uint32_t)pc[2])
#define WASM__PASSES_obj(depth) WASM__HAS_TYPE(depth)
#define WASM__PASSES_any(depth)                                                                           \
    ((ref & 1u) == 0 && (uintptr_t)ref - (uintptr_t)rt->gc_heap < (uintptr_t)rt->gc_heap_size && WASM__HAS_TYPE(depth))
#define WASM__PASSES_i31(depth) ((ref & 1u) != 0)
/* Whether ref passes test kind with the depth and flags in spec. */
#define WASM__PASSES(kind, spec) (ref == 0 ? ((spec) & WASM__TEST_NULLABLE) != 0 : WASM__PASSES_##kind(spec))
#define WASM__TEST_OP(name, operand, kind)                                                \
    WASM__OP(name) {                                                                      \
        const uint64_t w = pc[1], ref = (operand);                                        \
        const uint32_t spec = WASM__W2;                                                   \
        WASM__U(WASM__W0) = a = (uint32_t)(WASM__PASSES(kind, spec) != (int)(spec >> 15)); \
        WASM__NEXT(3);                                                                    \
    }
#define WASM__CAST_OP(name, operand, kind)                                                \
    WASM__OP(name) {                                                                      \
        const uint64_t w = pc[1], ref = (operand);                                        \
        const uint32_t spec = WASM__W2;                                                   \
        if (WASM__UNLIKELY(!WASM__PASSES(kind, spec))) {                                  \
            wasm__run_cast_failure(rt);                                                   \
            WASM__TRAP_OP(WASM_ERR_TRAP);                                                 \
        }                                                                                 \
        WASM__U(WASM__W0) = a = ref;                                                      \
        WASM__NEXT(3);                                                                    \
    }
#define WASM__REF_BRANCH_OP(name, operand, kind)                                          \
    WASM__OP(name) {                                                                      \
        const uint64_t w = pc[1], ref = (operand);                                        \
        const uint32_t spec = WASM__W1;                                                   \
        if (WASM__PASSES(kind, spec) != (int)(spec >> 15)) WASM__JUMP(WASM__WI < 0);      \
        WASM__NEXT(3);                                                                    \
    }
#define WASM__REF_TESTS(kind)                                                             \
    WASM__TEST_OP(test_##kind##_s, WASM__U(WASM__W1), kind)                               \
    WASM__TEST_OP(test_##kind##_a, a, kind)                                               \
    WASM__CAST_OP(cast_##kind##_s, WASM__U(WASM__W1), kind)                               \
    WASM__CAST_OP(cast_##kind##_a, a, kind)                                               \
    WASM__REF_BRANCH_OP(b_ref_##kind##_s, WASM__U(WASM__W0), kind)                        \
    WASM__REF_BRANCH_OP(b_ref_##kind##_a, a, kind)
WASM__REF_TESTS(obj)
WASM__REF_TESTS(any)
WASM__REF_TESTS(i31)
#undef WASM__REF_TESTS
#undef WASM__REF_BRANCH_OP
#undef WASM__CAST_OP
#undef WASM__TEST_OP
#undef WASM__PASSES
#undef WASM__PASSES_i31
#undef WASM__PASSES_any
#undef WASM__PASSES_obj
#undef WASM__HAS_TYPE

#define WASM__PASSES_OTHER(slot) \
    wasm__cast_matches(cf->func->module, (uint32_t)pc[2], (uint32_t)(pc[2] >> 32), &fp[slot])
WASM__OP(test_other) {
    const uint64_t w = pc[1];
    WASM__U(WASM__W0) = a = (uint32_t)(WASM__PASSES_OTHER(WASM__W1) != (int)(WASM__W2 >> 15));
    fa = 0;
    sa = 0;
    WASM__NEXT(3);
}
WASM__OP(cast_other) {
    const uint64_t w = pc[1];
    if (WASM__UNLIKELY(!WASM__PASSES_OTHER(WASM__W1))) {
        wasm__run_cast_failure(rt);
        WASM__TRAP_OP(WASM_ERR_TRAP);
    }
    WASM__U(WASM__W0) = a = WASM__U(WASM__W1);
    fa = 0;
    sa = 0;
    WASM__NEXT(3);
}
WASM__OP(b_ref_other) {
    const uint64_t w = pc[1];
    const int passes = WASM__PASSES_OTHER(WASM__W0);
    a = WASM__U(WASM__W0);
    fa = 0;
    sa = 0;
    if (passes != (int)(WASM__W1 >> 15)) WASM__JUMP(WASM__WI < 0);
    WASM__NEXT(3);
}
#undef WASM__PASSES_OTHER

/* Sets passes to whether the reference in slot, or null if spec allows it, has the descriptor in slot desc. */
#define WASM__TEST_DESCRIPTOR(slot, desc, spec)                                                              \
    int passes;                                                                                              \
    if (WASM__UNLIKELY(WASM__U(desc) == 0)) {                                                                \
        wasm__run_null_descriptor(rt);                                                                       \
        WASM__TRAP_OP(WASM_ERR_TRAP);                                                                        \
    }                                                                                                        \
    if (WASM__U(slot) == 0)                                                                                  \
        passes = ((spec) & WASM__TEST_NULLABLE) != 0;                                                        \
    else                                                                                                     \
        passes = (uint64_t)(uintptr_t)wasm__gc_slot_descriptor(rt, &fp[slot]) == WASM__U(desc)
WASM__OP(cast_desc) {
    const uint64_t w = pc[1];
    WASM__TEST_DESCRIPTOR(WASM__W1, WASM__W2, pc[2]);
    if (WASM__UNLIKELY(!passes)) {
        wasm__run_descriptor_failure(rt);
        WASM__TRAP_OP(WASM_ERR_TRAP);
    }
    WASM__U(WASM__W0) = a = WASM__U(WASM__W1);
    fa = 0;
    sa = 0;
    WASM__NEXT(3);
}
WASM__OP(b_desc) {
    const uint64_t w = pc[1];
    WASM__TEST_DESCRIPTOR(WASM__W0, WASM__W1, pc[2]);
    a = WASM__U(WASM__W0);
    fa = 0;
    sa = 0;
    if (passes != ((pc[2] & WASM__TEST_INVERT) != 0)) WASM__JUMP(WASM__WI < 0);
    WASM__NEXT(3);
}
#undef WASM__TEST_DESCRIPTOR

/* Handles name, an allocation of len words, by calling fn, a wasm__c_op_t that may collect. */
#define WASM__NEW_SLOW(name, fn, len)                                            \
    WASM__OP(name) {                                                             \
        cf->pc = pc + 1;                                                         \
        rt->exec->call_frame_sp = (uint32_t)(cf - rt->exec->call_frames) + 1u;   \
        rt->exec->sp = cf->base + cf->func->num_slots;                           \
        rt->run_error = fn(rt, fp, pc);                                          \
        if (WASM__UNLIKELY(rt->run_error != WASM_OK)) WASM__C_OP_STOPPED();      \
        a = WASM__U((uint16_t)pc[1]);                                            \
        fa = 0;                                                                  \
        sa = 0;                                                                  \
        WASM__NEXT(len);                                                         \
    }
#define WASM__FIELD_WORDS (((size_t)(pc[1] >> 48) + 1u) / 2u)
WASM__NEW_SLOW(new_2_slow, wasm__run_new_slow, 5)
WASM__NEW_SLOW(new_4_slow, wasm__run_new_slow, 6)
WASM__NEW_SLOW(new_n_slow, wasm__run_new_slow, 4u + WASM__FIELD_WORDS)
WASM__NEW_SLOW(new_fixed_slow, wasm__run_new_slow, 4u + WASM__FIELD_WORDS)
WASM__NEW_SLOW(new_0_slow, wasm__run_new_slow, 4)
WASM__NEW_SLOW(array_new_slow, wasm__run_array_new_slow, 5)
WASM__NEW_SLOW(array_new0_slow, wasm__run_array_new0_slow, 4)
#undef WASM__NEW_SLOW

/* Sets object to a new one of size bytes with its header set, or hands the op to slow. */
#define WASM__NEW_OBJECT(obj_kind, size, slow)                                                                   \
    uint8_t* const object = WASM__GC_STRESS ? NULL : (uint8_t*)wasm__gc_bump(rt, (size), WASM__GC_SPARE);        \
    if (WASM__UNLIKELY(!object)) WASM__HAND_TO(slow);                                                            \
    wasm__gc_track(rt, (wasm_gc_header_t*)(void*)object, (const wasm_comptype_t*)(uintptr_t)pc[2], (uint32_t)pc[3], \
                   (obj_kind), (size))
/* Copies the slot that the 32 bits at field name to the offset they name. An 8-byte copy serves fields of every size
 * because the ones after it are copied later. */
#define WASM__PUT_FIELD(field)                                                          \
    do {                                                                                \
        const uint32_t field_ = (uint32_t)(field);                                      \
        memcpy(object + (field_ >> 16), &fp[(uint16_t)field_], sizeof(*fp));            \
    } while (0)
#define WASM__NEW_DONE(len)                                    \
    do {                                                       \
        WASM__U(WASM__W0) = a = (uint64_t)(uintptr_t)object;   \
        WASM__NEXT(len);                                       \
    } while (0)
WASM__OP(new_2) {
    const uint64_t w = pc[1];
    WASM__NEW_OBJECT(WASM_GC_OBJ_STRUCT, (size_t)WASM__W2, new_2_slow);
    WASM__PUT_FIELD(pc[4]);
    WASM__PUT_FIELD(pc[4] >> 32);
    WASM__NEW_DONE(5);
}
WASM__OP(new_4) {
    const uint64_t w = pc[1];
    WASM__NEW_OBJECT(WASM_GC_OBJ_STRUCT, (size_t)WASM__W2, new_4_slow);
    WASM__PUT_FIELD(pc[4]);
    WASM__PUT_FIELD(pc[4] >> 32);
    WASM__PUT_FIELD(pc[5]);
    WASM__PUT_FIELD(pc[5] >> 32);
    WASM__NEW_DONE(6);
}
WASM__OP(new_n) {
    const uint64_t w = pc[1];
    size_t i;
    WASM__NEW_OBJECT(WASM_GC_OBJ_STRUCT, (size_t)WASM__W2, new_n_slow);
    for (i = 0; i < WASM__FIELD_WORDS; i++) {
        WASM__PUT_FIELD(pc[4u + i]);
        WASM__PUT_FIELD(pc[4u + i] >> 32);
    }
    WASM__NEW_DONE(4u + WASM__FIELD_WORDS);
}
WASM__OP(new_fixed) {
    const uint64_t w = pc[1];
    size_t i;
    WASM__NEW_OBJECT(WASM_GC_OBJ_ARRAY, (size_t)WASM__W2, new_fixed_slow);
    ((wasm_gc_array_t*)(void*)object)->length = (uint32_t)(pc[3] >> 32);
    for (i = 0; i < WASM__FIELD_WORDS; i++) {
        WASM__PUT_FIELD(pc[4u + i]);
        WASM__PUT_FIELD(pc[4u + i] >> 32);
    }
    WASM__NEW_DONE(4u + WASM__FIELD_WORDS);
}
#undef WASM__PUT_FIELD
#undef WASM__FIELD_WORDS

/* Writes pattern over the bytes from from up to to, and up to 7 more. */
#define WASM__FILL_WORDS(from, to, pattern)               \
    do {                                                  \
        uint8_t* fill_ = (from);                          \
        uint8_t* const end_ = (to);                       \
        const uint64_t pattern_ = (pattern);              \
        for (; fill_ < end_; fill_ += sizeof(pattern_)) { \
            memcpy(fill_, &pattern_, sizeof(pattern_));   \
            WASM__KEEP_LOOP(fill_);                       \
        }                                                 \
    } while (0)
WASM__OP(new_0) {
    const uint64_t w = pc[1];
    WASM__NEW_OBJECT(WASM_GC_OBJ_STRUCT, (size_t)WASM__W2, new_0_slow);
    WASM__FILL_WORDS(object + WASM__GC_STRUCT_HEADER_SIZE, object + WASM__W2, 0);
    WASM__NEW_DONE(4);
}
#define WASM__NEW_ARRAY(name, len, pattern)                                                                    \
    WASM__OP(name) {                                                                                           \
        const uint64_t w = pc[1];                                                                              \
        const uint32_t elem = (uint32_t)(pc[3] >> 32), count = (uint32_t)WASM__U(WASM__W2);                    \
        const uint64_t bytes = (uint64_t)count * WASM__ELEM_SIZE(elem);                                        \
        if (WASM__UNLIKELY(bytes > WASM__NEW_INLINE_BYTES)) WASM__HAND_TO(name##_slow);                        \
        {                                                                                                      \
            const size_t size = WASM__ELEM_OFFSET(elem) + (size_t)bytes;                                       \
            WASM__NEW_OBJECT(WASM_GC_OBJ_ARRAY, size, name##_slow);                                            \
            ((wasm_gc_array_t*)(void*)object)->length = count;                                                 \
            WASM__FILL_WORDS(object + WASM__ELEM_OFFSET(elem), object + size, pattern);                        \
            WASM__NEW_DONE(len);                                                                               \
        }                                                                                                      \
    }
WASM__NEW_ARRAY(array_new, 5, (WASM__U(WASM__W1) << WASM__ELEM_SHIFT(elem) >> WASM__ELEM_SHIFT(elem)) * pc[4])
WASM__NEW_ARRAY(array_new0, 4, 0)
#undef WASM__NEW_ARRAY
#undef WASM__FILL_WORDS
#undef WASM__NEW_DONE
#undef WASM__NEW_OBJECT

WASM__C_OP(struct_new, wasm__run_struct_new, 3)
WASM__C_OP(struct_new_desc, wasm__run_struct_new_desc, 3)
WASM__C_OP(array_newc, wasm__run_array_new, 3)
WASM__C_OP(array_new_fixed, wasm__run_array_new_fixed, 3)
WASM__C_OP(array_new_data, wasm__run_array_new_data, 3)
WASM__C_OP(array_new_elem, wasm__run_array_new_elem, 3)
WASM__C_OP(array_fill, wasm__run_array_fill, 2)
WASM__C_OP(array_copy, wasm__run_array_copy, 2)
WASM__C_OP(array_init_data, wasm__run_array_init_data, 3)
WASM__C_OP(array_init_elem, wasm__run_array_init_elem, 3)
WASM__C_OP(any_convert, wasm__run_any_convert, 2)
WASM__C_OP(extern_convert, wasm__run_extern_convert, 2)
#undef WASM__CHECK_OBJECT
#undef WASM__NON_NULL
#undef WASM__OBJECT
