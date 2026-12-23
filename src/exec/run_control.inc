/* Handlers of branches, calls, and returns. */

WASM__OP(unreachable) { WASM__TRAP_OP(WASM_ERR_UNREACHABLE); }

WASM__OP(br) { const uint64_t w = pc[1]; WASM__JUMP(0); }
WASM__OP(brl) { const uint64_t w = pc[1]; WASM__JUMP(1); }
/* A branch of len words, if test sets taken, and with name followed by l the one that polls for interrupts. */
#define WASM__BRANCH_OP(ops, len, poll, test) \
    ops {                                     \
        const uint64_t w = pc[1];             \
        int taken;                            \
        test;                                 \
        if (taken) WASM__JUMP(poll);          \
        WASM__NEXT(len);                      \
    }
#if WASM__SHARES_CODE
#define WASM__SAME_BRANCH(name) WASM__OP(name) WASM__OP(name##l)
#define WASM__BRANCH(name, len, test) WASM__BRANCH_OP(WASM__SAME_BRANCH(name), len, 1, test)
#else
#define WASM__SAME_BRANCH(name)
#define WASM__BRANCH(name, len, test)               \
    WASM__BRANCH_OP(WASM__OP(name), len, 0, test)   \
    WASM__BRANCH_OP(WASM__OP(name##l), len, 1, test)
#endif
WASM__BRANCH(br_nz_s, 2, taken = (uint32_t)WASM__U(WASM__W0) != 0)
WASM__BRANCH(br_nz_a, 2, taken = (uint32_t)a != 0)
WASM__BRANCH(br_z_s, 2, taken = (uint32_t)WASM__U(WASM__W0) == 0)
WASM__BRANCH(br_z_a, 2, taken = (uint32_t)a == 0)
WASM__BRANCH(b_tst_nz_s, 2, taken = (WASM__U(WASM__W0) & WASM__W1) != 0)
WASM__BRANCH(b_tst_nz_a, 2, taken = (a & WASM__W1) != 0)
WASM__BRANCH(b_tst_z_s, 2, taken = (WASM__U(WASM__W0) & WASM__W1) == 0)
WASM__BRANCH(b_tst_z_a, 2, taken = (a & WASM__W1) == 0)

#define WASM__BR_CMP(name, T, S, X, Y, e, len)       \
    WASM__BRANCH(name, len, typedef T ut; typedef S st; \
                 const ut x = (ut)(X); const ut y = (ut)(Y); (void)sizeof(st); taken = (e))
#define WASM__IMM16 (int16_t)WASM__W1
#define WASM__INT_BR(n, e, p, T, S)                                                       \
    WASM__SAME_BRANCH(p##n##_as)                                                          \
    WASM__SAME_BRANCH(p##n##_sa)                                                          \
    WASM__BR_CMP(p##n##_ss, T, S, WASM__U(WASM__W0), WASM__U(WASM__W1), e, 2)             \
    WASM__SAME_BRANCH(p##n##_ai)                                                          \
    WASM__BR_CMP(p##n##_si, T, S, WASM__U(WASM__W0), WASM__IMM16, e, 2)                   \
    WASM__SAME_BRANCH(p##n##_aw)                                                          \
    WASM__BR_CMP(p##n##_sw, T, S, WASM__U(WASM__W0), pc[2], e, 3)                         \
    WASM__OWN_CODE(WASM__BR_CMP(p##n##_as, T, S, a, WASM__U(WASM__W1), e, 2)              \
                   WASM__BR_CMP(p##n##_sa, T, S, WASM__U(WASM__W0), a, e, 2)              \
                   WASM__BR_CMP(p##n##_ai, T, S, a, WASM__IMM16, e, 2)                    \
                   WASM__BR_CMP(p##n##_aw, T, S, a, pc[2], e, 3))
WASM__OP_INT_CMPS(WASM__INT_BR, b_i32_, uint32_t, int32_t)
WASM__OP_INT_CMPS(WASM__INT_BR, b_i64_, uint64_t, int64_t)
#undef WASM__INT_BR

#define WASM__COUNT_OP(name, T, S, Y, e)                                   \
    WASM__OP(name) {                                                       \
        typedef T ut;                                                      \
        typedef S st;                                                      \
        const uint64_t w = pc[1];                                          \
        const uint64_t step = pc[2];                                       \
        const ut x = (ut)(WASM__U(WASM__W0) + (uint64_t)(int64_t)(int32_t)(uint32_t)step); \
        const ut y = (ut)(Y);                                              \
        (void)sizeof(st);                                                  \
        WASM__U(WASM__W0) = a = x;                                         \
        if (e) {                                                           \
            pc += WASM__WI;                                                \
            if (WASM__UNLIKELY(wasm__run_interrupted(rt))) {               \
                pc -= step >> 32;                                          \
                WASM__INTERRUPTED();                                       \
            }                                                              \
            WASM__DISPATCH();                                              \
        }                                                                  \
        WASM__NEXT(3);                                                     \
    }
#define WASM__COUNT(n, e, p, T, S)                               \
    WASM__COUNT_OP(p##n##_s, T, S, WASM__U(WASM__W1), e)         \
    WASM__COUNT_OP(p##n##_i, T, S, WASM__IMM16, e)
WASM__OP_COUNT_CMPS(WASM__COUNT, count32_, uint32_t, int32_t)
WASM__OP_COUNT_CMPS(WASM__COUNT, count64_, uint64_t, int64_t)
#undef WASM__COUNT
#undef WASM__COUNT_OP
#undef WASM__IMM16
#undef WASM__BR_CMP

#define WASM__FLT_BR_OP(name, c, X, xi, Y, yi, e) \
    WASM__BRANCH(name, 2, WASM__TYPE_##c x; WASM__TYPE_##c y; X##c(x, xi); Y##c(y, yi); taken = (e))
#define WASM__FLT_BR3(n, c, e)                                                            \
    WASM__SAME_BRANCH(n##_as)                                                             \
    WASM__SAME_BRANCH(n##_sa)                                                             \
    WASM__FLT_BR_OP(n##_ss, c, WASM__SLOT_, WASM__W0, WASM__SLOT_, WASM__W1, e)           \
    WASM__OWN_CODE(WASM__FLT_BR_OP(n##_as, c, WASM__ACC_, 0, WASM__SLOT_, WASM__W1, e)    \
                   WASM__FLT_BR_OP(n##_sa, c, WASM__SLOT_, WASM__W0, WASM__ACC_, 0, e))
#define WASM__FLT_BR(n, e, c) WASM__FLT_BR3(b_##c##_##n##_nz, c, e) WASM__FLT_BR3(b_##c##_##n##_z, c, !(e))
WASM__OP_FLT_CMPS(WASM__FLT_BR, f32)
WASM__OP_FLT_CMPS(WASM__FLT_BR, f64)
#undef WASM__FLT_BR
#undef WASM__FLT_BR3
#undef WASM__FLT_BR_OP
#undef WASM__SAME_BRANCH
#undef WASM__BRANCH
#undef WASM__BRANCH_OP

/* A jump with the addition, move, or constant before it. */
WASM__OP(add32_brl) {
    const uint64_t w = pc[1];
    WASM__U(WASM__W0) = a = (uint32_t)(WASM__U(WASM__W0) + (uint64_t)(int64_t)(int16_t)WASM__W1);
    WASM__JUMP(1);
}
WASM__OP(add64_brl) {
    const uint64_t w = pc[1];
    WASM__U(WASM__W0) = a = WASM__U(WASM__W0) + (uint64_t)(int64_t)(int16_t)WASM__W1;
    WASM__JUMP(1);
}
WASM__OP(mov_br) { const uint64_t w = pc[1]; WASM__U(WASM__W0) = a = WASM__U(WASM__W1); WASM__JUMP(0); }
WASM__OP(const_br) {
    const uint64_t w = pc[1];
    WASM__U(WASM__W0) = a = (uint64_t)(int64_t)(int16_t)WASM__W1;
    WASM__JUMP(0);
}

/* The upper half of each word after the operand word is the distance to a target. */
#define WASM__BR_TABLE(name, index)              \
    WASM__OP(name) {                             \
        const uint64_t w = pc[1];                \
        uint32_t i = (uint32_t)(index);          \
        int64_t distance;                        \
        if (i > WASM__WU) i = WASM__WU;          \
        distance = (int64_t)pc[2 + (size_t)i] >> 32; \
        pc += distance;                          \
        if (distance <= 0) WASM__POLL();         \
        WASM__DISPATCH();                        \
    }
WASM__BR_TABLE(br_table_s, WASM__U(WASM__W0))
WASM__BR_TABLE(br_table_a, a)
#undef WASM__BR_TABLE

/* A stop leaves the block's cost as a debt, and resuming goes on past the op. */
WASM__OP(charge) {
    const uint64_t units = pc[1];
    if (WASM__UNLIKELY(rt->fuel < units)) {
        rt->fuel_debt = units - rt->fuel;
        rt->fuel = 0;
        rt->resume_pc = pc + 2;
        WASM__TRAP_OP(WASM_ERR_OUT_OF_FUEL);
    }
    rt->fuel -= units;
    WASM__NEXT(2);
}

WASM__OP(ret0) { WASM__RETURN(); }
WASM__OP(ret_s) { const uint64_t w = pc[1]; WASM__U(0) = a = WASM__U(WASM__W0); WASM__RETURN(); }
WASM__OP(ret_a) { WASM__U(0) = a; WASM__RETURN(); }
WASM__OP(ret_f64) { const uint64_t w = pc[1]; WASM__SET_b64(0, WASM__U(WASM__W0)); WASM__RETURN(); }
WASM__OP(ret_f32) { const uint64_t w = pc[1]; WASM__SET_b32(0, (uint32_t)WASM__U(WASM__W0)); WASM__RETURN(); }
WASM__OP(ret_v) {
    const uint64_t w = pc[1];
    WASM__MOVE_V128(0, WASM__W0);
    WASM__RETURN();
}
/* gset32_sum and gset64_sum, then a return of nothing or of W1. */
WASM__OP(gset32_ret0) {
    const uint64_t w = pc[1];
    *(uint32_t*)(uintptr_t)pc[2] = (uint32_t)WASM__U(WASM__W0) + WASM__WU;
    WASM__RETURN();
}
WASM__OP(gset64_ret0) {
    const uint64_t w = pc[1];
    *(uint64_t*)(uintptr_t)pc[2] = WASM__U(WASM__W0) + (uint64_t)WASM__WI;
    WASM__RETURN();
}
WASM__OP(gset32_ret) {
    const uint64_t w = pc[1];
    *(uint32_t*)(uintptr_t)pc[2] = (uint32_t)WASM__U(WASM__W0) + WASM__WU;
    WASM__U(0) = a = WASM__U(WASM__W1);
    WASM__RETURN();
}
WASM__OP(gset64_ret) {
    const uint64_t w = pc[1];
    *(uint64_t*)(uintptr_t)pc[2] = WASM__U(WASM__W0) + (uint64_t)WASM__WI;
    WASM__U(0) = a = WASM__U(WASM__W1);
    WASM__RETURN();
}
WASM__OP(enter32) { WASM__ENTER_FRAME(uint32_t); }
WASM__OP(enter64) { WASM__ENTER_FRAME(uint64_t); }
WASM__OP(yielded) { WASM__RETURN(); }
WASM__OP(retn) {
    const uint64_t w = pc[1];
    uint32_t i;
    for (i = 0; i < WASM__WU; i++) fp[i] = fp[WASM__W0 + i];
    WASM__RETURN();
}
WASM__OP(exit) {
    rt->run_error = WASM_OK;
    WASM__LEAVE();
}
WASM__OP(reload) {
    wasm__run_set_module(rt, cf->func->module);
    WASM__LOAD_MEMORY();
    pc = cf->pc;
    WASM__DISPATCH();
}

/* Calls callee, any function, up slots above fp, to return to next. */
#define WASM__CALL_OUT(up, next) WASM__SHARED_CALL(call_out, WASM__CALL_OUT_BODY, up, next)
/* Pushes a frame for callee, a function of the running module, up slots above fp, to return to next, or hands
 * the op to the handler of slow if the frame needs more than that. */
#define WASM__ENTER(up, next, slow) WASM__ENTER_AS(enter, up, next, slow)
#define WASM__ENTER_AS(label, up, next, slow)                                                            \
    do {                                                                                                 \
        wasm__slot_t* const base_ = fp + (up);                                                           \
        if (WASM__UNLIKELY(WASM__STACK_STRESS || (size_t)(rt->slots_end - base_) < callee->frame_slots || \
                           cf == rt->last_frame))                                                        \
            WASM__HAND_TO(slow);                                                                         \
        WASM__SHARED_CALL(label, WASM__BODY_##label, up, next);                                            \
    } while (0)

#define WASM__CALL_IMPORT(name, up)                      \
    WASM__OP(name) {                                     \
        const uint64_t w = pc[1];                        \
        wasm_func_t* callee = (wasm_func_t*)(uintptr_t)pc[2]; \
        WASM__CALL_OUT((uint32_t)(up), pc + 3);          \
    }
WASM__CALL_IMPORT(call_import, WASM__W0)
WASM__CALL_IMPORT(call_w, w)
#undef WASM__CALL_IMPORT
#define WASM__CALL_AS(name, prepare, label)                                   \
    WASM__OP(name) {                                                          \
        const uint64_t w = pc[1];                                             \
        wasm_func_t* callee = (wasm_func_t*)(uintptr_t)pc[2];                 \
        prepare;                                                              \
        WASM__ENTER_AS(label, WASM__W0, pc + 3, call_import);                 \
    }
#define WASM__CALL(name, prepare)                                             \
    WASM__SAME_OP(name##_framed)                                              \
    WASM__CALL_AS(name, prepare, enter)                                       \
    WASM__OWN_CODE(WASM__CALL_AS(name##_framed, prepare, enter_framed))
WASM__CALL(call, (void)0)
WASM__CALL(call_mov, WASM__U(WASM__W0 + (WASM__W3 & 0xFFu)) = WASM__U(WASM__W1);
           WASM__U(WASM__W0 + (WASM__W3 >> 8)) = WASM__U(WASM__W2))
WASM__CALL(call_const, WASM__U(WASM__W0 + WASM__W3) = (uint64_t)(int64_t)(int16_t)WASM__W1)
#undef WASM__CALL
#undef WASM__CALL_AS

/* Set id to the function reference a dynamic call's operand names. */
#define WASM__INDIRECT_ID(operand)                                                                    \
    do {                                                                                              \
        const wasm_table_t* table_ = (const wasm_table_t*)(uintptr_t)pc[2];                           \
        const uint64_t index_ = table_->is_64 ? (operand) : (uint32_t)(operand);                      \
        if (WASM__UNLIKELY(index_ >= table_->size || !table_->elems)) WASM__TRAP_OP(WASM_ERR_UNDEFINED_ELEMENT); \
        id = table_->elems[index_].of.funcref;                                                        \
        if (WASM__UNLIKELY(id == UINT32_MAX)) WASM__TRAP_OP(WASM_ERR_UNINITIALIZED_TABLE);            \
    } while (0)
#define WASM__REF_ID(operand)                    \
    do {                                         \
        const uint64_t ref_ = (operand);         \
        if (WASM__UNLIKELY(ref_ == 0)) {         \
            wasm__run_null_function(rt);         \
            WASM__TRAP_OP(WASM_ERR_TRAP);        \
        }                                        \
        id = (uint32_t)ref_ - 1u;                \
    } while (0)
/* Sets callee to the function find finds, for a call through type. */
#define WASM__FIND_CALLEE(find, operand, type)                                                           \
    do {                                                                                                 \
        uint32_t id;                                                                                     \
        find(operand);                                                                                   \
        if (id >= rt->num_func_refs || !rt->func_refs[id].module) WASM__TRAP_OP(WASM_ERR_MALFORMED);     \
        callee = &rt->func_refs[id].module->funcs[rt->func_refs[id].func_idx];                           \
        if ((callee->type_idx != (type) || callee->module != cf->func->module) &&                        \
            !wasm__indirect_callee_matches(cf->func->module, (type), callee->module, callee))            \
            WASM__TRAP_OP(WASM_ERR_INDIRECT_CALL_TYPE_MISMATCH);                                         \
    } while (0)
#define WASM__CALL_ANY(name, find, up, len)                 \
    WASM__OP(name) {                                        \
        const uint64_t w = pc[1];                           \
        wasm_func_t* callee;                                \
        WASM__FIND_CALLEE(find, a, WASM__WU);               \
        WASM__CALL_OUT((uint32_t)(up), pc + (len));         \
    }
WASM__CALL_ANY(call_indirect_out, WASM__INDIRECT_ID, WASM__W0, 3)
WASM__CALL_ANY(call_indirect_w, WASM__INDIRECT_ID, w, 3)
WASM__CALL_ANY(call_ref_out, WASM__REF_ID, WASM__W0, 2)
WASM__CALL_ANY(call_ref_w, WASM__REF_ID, w, 2)
#undef WASM__CALL_ANY
/* Calls to functions of the running module; the rest go to the handler of slow, which takes the operand in a. */
#define WASM__CALL_DYNAMIC(name, find, operand, len, slow)                                               \
    WASM__OP(name) {                                                                                     \
        const uint64_t w = pc[1];                                                                        \
        const wasm_module_t* mod = cf->func->module;                                                     \
        wasm_func_t* callee;                                                                             \
        uint32_t id;                                                                                     \
        a = (operand);                                                                                   \
        find(a);                                                                                         \
        if (WASM__UNLIKELY(id >= rt->num_func_refs || rt->func_refs[id].module != mod)) WASM__HAND_TO(slow); \
        callee = &mod->funcs[rt->func_refs[id].func_idx];                                                \
        if (WASM__UNLIKELY(callee->type_idx != WASM__WU) &&                                              \
            (callee->matched_type != WASM__WU || callee->matched_module != mod->identity))               \
            WASM__HAND_TO(slow);                                                                         \
        WASM__ENTER(WASM__W0, pc + (len), slow);                                                         \
    }
WASM__CALL_DYNAMIC(call_indirect_s, WASM__INDIRECT_ID, WASM__U(WASM__W1), 3, call_indirect_out)
WASM__CALL_DYNAMIC(call_indirect_a, WASM__INDIRECT_ID, a, 3, call_indirect_out)
WASM__CALL_DYNAMIC(call_ref_s, WASM__REF_ID, WASM__U(WASM__W1), 2, call_ref_out)
WASM__CALL_DYNAMIC(call_ref_a, WASM__REF_ID, a, 2, call_ref_out)
#undef WASM__CALL_DYNAMIC
#undef WASM__ENTER
#undef WASM__ENTER_AS
#undef WASM__CALL_OUT

/* Tail calls take WU argument slots from slot (uint32_t)w up. */
#define WASM__TAIL_CALL_OUT(next)                                                       \
    do {                                                                                \
        wasm_error_t err_ = wasm__run_tail_call(rt, cf, callee, (uint32_t)w, WASM__WU, (next)); \
        if (err_ == WASM__ERR_RETURN_FRAME) WASM__LEAVE();                              \
        cf = WASM__TOP_FRAME();                                                         \
        if (err_ == WASM__ERR_CALL_FRAME) WASM__START_FRAME();                          \
        if (WASM__UNLIKELY(err_ != WASM_OK)) WASM__TRAP_OP(err_);                       \
        WASM__LOAD_FRAME();                                                             \
        WASM__LOAD_RESULT();                                                            \
        WASM__RETURN();                                                                 \
    } while (0)
WASM__OP(tail_import) {
    const uint64_t w = pc[1];
    wasm_func_t* callee = (wasm_func_t*)(uintptr_t)pc[2];
    WASM__TAIL_CALL_OUT(pc + 3);
}
WASM__OP(tail_call) {
    const uint64_t w = pc[1];
    wasm_func_t* callee = (wasm_func_t*)(uintptr_t)pc[2];
    uint32_t i;
    if (WASM__UNLIKELY(WASM__STACK_STRESS || (size_t)(rt->slots_end - fp) < callee->frame_slots))
        WASM__HAND_TO(tail_import);
    for (i = 0; i < WASM__WU; i++) fp[i] = fp[(size_t)(uint32_t)w + i];
    cf->func = callee;
    WASM__START(WASM__DISPATCH());
}
WASM__OP(tail_indirect) {
    const uint64_t w = pc[1];
    wasm_func_t* callee;
    WASM__FIND_CALLEE(WASM__INDIRECT_ID, a, (uint32_t)pc[3]);
    WASM__TAIL_CALL_OUT(pc + 4);
}
WASM__OP(tail_ref) {
    const uint64_t w = pc[1];
    wasm_func_t* callee;
    WASM__FIND_CALLEE(WASM__REF_ID, a, (uint32_t)pc[2]);
    WASM__TAIL_CALL_OUT(pc + 3);
}
#undef WASM__TAIL_CALL_OUT
#undef WASM__FIND_CALLEE
#undef WASM__REF_ID
#undef WASM__INDIRECT_ID
