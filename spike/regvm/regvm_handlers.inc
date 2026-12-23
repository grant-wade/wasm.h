/* Handler bodies, compiled as tail-calling functions or as labels of one function. */

#define W0 ((uint16_t)w)
#define W1 ((uint16_t)(w >> 16))
#define W2 ((uint16_t)(w >> 32))
#define W3 ((uint16_t)(w >> 48))
#define WI ((int64_t)w >> 32)
#define WU ((uint32_t)(w >> 32))
#define U(i) (fp[i].u64)

#define RV_DIV0(y) if (RV_UNLIKELY(y == 0)) RV_TRAP(WASM_ERR_DIV_BY_ZERO)
#define RV_POLL() \
    if (RV_UNLIKELY(*(const volatile size_t*)vm->interrupt != 0)) RV_TRAP(WASM_ERR_INTERRUPTED)
#define RV_JUMP(poll)      \
    do {                   \
        pc += WI;          \
        if (poll) RV_POLL(); \
        RV_DISPATCH();     \
    } while (0)
#define RV_RELOAD_MEM()    \
    do {                   \
        mem = vm->mem_data; \
        msize = vm->mem_size; \
        fa = 0;            \
        sa = 0;            \
    } while (0)

OP(unsupported) { RV_TRAP(RV_ERR_UNSUPPORTED); }
OP(unreachable) { RV_TRAP(WASM_ERR_UNREACHABLE); }
OP(halt) { RV_EXIT(); }

OP(mov) { uint64_t w = pc[1]; U(W0) = a = U(W1); RV_NEXT(2); }
OP(mov2) { uint64_t w = pc[1]; U(W0) = U(W1); U(W2) = a = U(W3); RV_NEXT(2); }
OP(const32) { uint64_t w = pc[1]; U(W0) = a = (uint64_t)WI; RV_NEXT(2); }
OP(const64) { uint64_t w = pc[1]; U(W0) = a = pc[2]; RV_NEXT(3); }

OP(br) { uint64_t w = pc[1]; RV_JUMP(0); }
OP(brl) { uint64_t w = pc[1]; RV_JUMP(1); }
#define RV_BR(name, cond, poll) \
    OP(name) { uint64_t w = pc[1]; if (cond) RV_JUMP(poll); RV_NEXT(2); }
RV_BR(br_nz_s, (uint32_t)U(W0) != 0, 0)
RV_BR(br_nz_a, (uint32_t)a != 0, 0)
RV_BR(br_nz_sl, (uint32_t)U(W0) != 0, 1)
RV_BR(br_nz_al, (uint32_t)a != 0, 1)
RV_BR(br_z_s, (uint32_t)U(W0) == 0, 0)
RV_BR(br_z_a, (uint32_t)a == 0, 0)
RV_BR(br_z_sl, (uint32_t)U(W0) == 0, 1)
RV_BR(br_z_al, (uint32_t)a == 0, 1)

#define RV_BR_TABLE(name, index)                 \
    OP(name) {                                   \
        uint64_t w = pc[1];                      \
        uint32_t i = (uint32_t)(index);          \
        int64_t rel;                             \
        if (i > WU) i = WU;                      \
        rel = (int64_t)pc[2 + i] >> 32;          \
        pc += rel;                               \
        if (rel < 0) RV_POLL();                  \
        RV_DISPATCH();                           \
    }
RV_BR_TABLE(br_table_s, U(W0))
RV_BR_TABLE(br_table_a, a)

#define RV_RETURN_TO(slot)                                   \
    do {                                                     \
        pc = (const uint64_t*)(uintptr_t)(slot);             \
        fp -= (uint16_t)pc[-2];                              \
        RV_DISPATCH();                                       \
    } while (0)
OP(ret0) { uint64_t w = pc[1]; RV_RETURN_TO(U(W1)); }
OP(ret_s) { uint64_t w = pc[1]; uint64_t to = U(W1); U(0) = a = U(W0); RV_RETURN_TO(to); }
OP(ret_a) { uint64_t w = pc[1]; uint64_t to = U(W1); U(0) = a; RV_RETURN_TO(to); }
OP(ret_f64) { uint64_t w = pc[1]; uint64_t to = U(W1); fp[0].f64 = fa = fp[W0].f64; RV_RETURN_TO(to); }
OP(ret_f32) {
    uint64_t w = pc[1];
    uint64_t to = U(W1);
    sa = wasm__slot_f32(&fp[W0]);
    wasm__slot_set_f32(&fp[0], sa);
    RV_RETURN_TO(to);
}
OP(retn) {
    uint64_t w = pc[1];
    uint64_t to = U(W1);
    uint32_t i;
    for (i = 0; i < WU; i++) U(i) = U(W0 + i);
    RV_RETURN_TO(to);
}

/* Enters f with its frame at n; it returns to ret, whose call word is at ret[-2]. */
#define RV_ENTER(f, n, ret)                                                              \
    do {                                                                                 \
        wasm__slot_t* n_ = (n);                                                          \
        const rv_func_t* f_ = (f);                                                       \
        uint64_t ret_ = (ret);                                                           \
        if (RV_UNLIKELY((size_t)(vm->stack_end - n_) < f_->frame_slots))                 \
            RV_TRAP(WASM_ERR_CALL_STACK_EXHAUSTED);                                      \
        fp = n_;                                                                         \
        if (f_->zero_end) {                                                              \
            wasm__slot_t* z_ = n_ + f_->zero_start;                                      \
            wasm__slot_t* e_ = n_ + f_->zero_end;                                        \
            do {                                                                         \
                z_[0].u64 = 0;                                                           \
                z_[1].u64 = 0;                                                           \
                z_ += 2;                                                                 \
                __asm__ volatile("" : "+r"(z_));                                         \
            } while (z_ < e_);                                                           \
        }                                                                                \
        n_[f_->ret_slot].u64 = ret_;                                                     \
        pc = f_->code;                                                                   \
        RV_POLL();                                                                       \
        RV_DISPATCH();                                                                   \
    } while (0)

OP(call) {
    uint64_t w = pc[1];
    RV_ENTER((const rv_func_t*)(uintptr_t)pc[2], fp + W0, (uint64_t)(uintptr_t)(pc + 3));
}
OP(call_ind) {
    uint64_t w = pc[1];
    const wasm_table_t* table = (const wasm_table_t*)(uintptr_t)pc[2];
    uint64_t index = table->is_64 ? U(W1) : (uint32_t)U(W1);
    const wasm_func_t* callee;
    const wasm_func_ref_t* ref;
    uint32_t id;

    if (RV_UNLIKELY(index >= table->size)) RV_TRAP(WASM_ERR_UNDEFINED_ELEMENT);
    id = table->elems[index].of.funcref;
    if (RV_UNLIKELY(id == UINT32_MAX)) RV_TRAP(WASM_ERR_UNINITIALIZED_TABLE);
    ref = &vm->rt->func_refs[id];
    if (RV_UNLIKELY(ref->module != vm->mod)) RV_TRAP(RV_ERR_UNSUPPORTED);
    callee = &vm->mod->funcs[ref->func_idx];
    if (RV_UNLIKELY(callee->type_idx != WU) &&
        !wasm__indirect_callee_matches(vm->mod, WU, vm->mod, (wasm_func_t*)(uintptr_t)callee))
        RV_TRAP(WASM_ERR_INDIRECT_CALL_TYPE_MISMATCH);
    if (RV_UNLIKELY(callee->is_import)) {
        wasm_error_t err = rv_host_call(vm, callee, fp + W0);
        if (err != WASM_OK) RV_TRAP(err);
        RV_RELOAD_MEM();
        a = U(W0);
        RV_NEXT(3);
    }
    RV_ENTER(&vm->funcs[ref->func_idx], fp + W0, (uint64_t)(uintptr_t)(pc + 3));
}
OP(call_host) {
    uint64_t w = pc[1];
    wasm_error_t err = rv_host_call(vm, (const wasm_func_t*)(uintptr_t)pc[2], fp + W0);
    if (RV_UNLIKELY(err != WASM_OK)) RV_TRAP(err);
    RV_RELOAD_MEM();
    a = U(W0);
    RV_NEXT(3);
}
OP(ret_call) {
    uint64_t w = pc[1];
    uint64_t to = U(W1);
    uint32_t i;
    for (i = 0; i < WU; i++) U(i) = U(W0 + i);
    RV_ENTER((const rv_func_t*)(uintptr_t)pc[2], fp, to);
}

OP(select_s) { uint64_t w = pc[1]; U(W0) = a = (uint32_t)U(W3) ? U(W1) : U(W2); RV_NEXT(2); }
OP(select_a) { uint64_t w = pc[1]; U(W0) = a = (uint32_t)a ? U(W1) : U(W2); RV_NEXT(2); }

OP(gget32) { uint64_t w = pc[1]; U(W0) = a = *(const uint32_t*)(uintptr_t)pc[2]; RV_NEXT(3); }
OP(gget64) { uint64_t w = pc[1]; U(W0) = a = *(const uint64_t*)(uintptr_t)pc[2]; RV_NEXT(3); }
OP(gset32_s) { uint64_t w = pc[1]; *(uint32_t*)(uintptr_t)pc[2] = (uint32_t)U(W0); RV_NEXT(3); }
OP(gset64_s) { uint64_t w = pc[1]; *(uint64_t*)(uintptr_t)pc[2] = U(W0); RV_NEXT(3); }
OP(gset32_a) { *(uint32_t*)(uintptr_t)pc[2] = (uint32_t)a; RV_NEXT(3); }
OP(gset64_a) { *(uint64_t*)(uintptr_t)pc[2] = a; RV_NEXT(3); }

OP(mem_size) { uint64_t w = pc[1]; U(W0) = a = wasm__memory_pages(vm->memory); RV_NEXT(2); }
OP(mem_grow) {
    uint64_t w = pc[1];
    uint64_t pages = vm->memory->is_64 ? U(W1) : (uint32_t)U(W1);
    int64_t res = rv_grow(vm, pages);
    RV_RELOAD_MEM();
    U(W0) = a = vm->memory->is_64 ? (uint64_t)res : (uint32_t)res;
    RV_NEXT(2);
}
OP(cpy) {
    uint64_t w = pc[1];
    if (RV_UNLIKELY(!rv_copy(vm, U(W0), U(W1), U(W2)))) RV_TRAP(WASM_ERR_OUT_OF_BOUNDS);
    fa = 0;
    sa = 0;
    RV_NEXT(2);
}
OP(fill) {
    uint64_t w = pc[1];
    if (RV_UNLIKELY(!rv_fill(vm, U(W0), U(W1), U(W2)))) RV_TRAP(WASM_ERR_OUT_OF_BOUNDS);
    fa = 0;
    sa = 0;
    RV_NEXT(2);
}
#define RV_CPY(n, name, t)                                                                    \
    OP(name##n) {                                                                             \
        uint64_t w = pc[1];                                                                   \
        uint64_t d = (t)U(W0), s = (t)U(W1);                                                  \
        uint64_t tmp[n / 8];                                                                  \
        if (RV_UNLIKELY(d > msize - n || s > msize - n)) RV_TRAP(WASM_ERR_OUT_OF_BOUNDS);     \
        memcpy(tmp, mem + s, n);                                                              \
        memcpy(mem + d, tmp, n);                                                              \
        RV_NEXT(2);                                                                           \
    }
#define RV_ZERO(n, name, t)                                                                   \
    OP(name##n) {                                                                             \
        uint64_t w = pc[1];                                                                   \
        uint64_t d = (t)U(W0);                                                                \
        if (RV_UNLIKELY(d > msize - n)) RV_TRAP(WASM_ERR_OUT_OF_BOUNDS);                      \
        memset(mem + d, 0, n);                                                                \
        RV_NEXT(2);                                                                           \
    }
RV_COPY_SIZES(RV_CPY, cpy32_, uint32_t)
RV_COPY_SIZES(RV_CPY, cpy64_, uint64_t)
RV_COPY_SIZES(RV_ZERO, zero32_, uint32_t)
RV_COPY_SIZES(RV_ZERO, zero64_, uint64_t)

/* Integer binary operations: x and y from the operands op names, r to W0. */
#define RV_IB(op, T, ST, X_, Y_, ...)                   \
    OP(op) {                                            \
        typedef T ut;                                   \
        typedef ST st;                                  \
        enum { sh = sizeof(ut) * 8 - 1 };               \
        uint64_t w = pc[1];                             \
        ut x = (ut)(X_), y = (ut)(Y_), r;               \
        (void)sizeof(st);                               \
        (void)sh;                                       \
        __VA_ARGS__;                                    \
        U(W0) = a = (uint64_t)r;                        \
        RV_NEXT(2);                                     \
    }
#define RV_IB6(n, stmt, T, ST)                          \
    RV_IB(n##_ss, T, ST, U(W1), U(W2), stmt)            \
    RV_IB(n##_as, T, ST, a, U(W2), stmt)                \
    RV_IB(n##_sa, T, ST, U(W1), a, stmt)                \
    RV_IB(n##_si, T, ST, U(W1), WI, stmt)               \
    RV_IB(n##_ai, T, ST, a, WI, stmt)                   \
    RV_IB(n##_is, T, ST, WI, U(W1), stmt)
#define RV_D_ICMP(n, e, p, T, ST) RV_IB6(p##n, r = (e), T, ST)
#define RV_D_IBIN(n, stmt, p, T, ST) RV_IB6(p##n, stmt, T, ST)
RV_INT_CMPS(RV_D_ICMP, i32_, uint32_t, int32_t)
RV_INT_CMPS(RV_D_ICMP, i64_, uint64_t, int64_t)
RV_INT_BINS(RV_D_IBIN, i32_, uint32_t, int32_t)
RV_INT_BINS(RV_D_IBIN, i64_, uint64_t, int64_t)

#define RV_CB(op, T, ST, X_, Y_, e, poll)               \
    OP(op) {                                            \
        typedef T ut;                                   \
        typedef ST st;                                  \
        uint64_t w = pc[1];                             \
        ut x = (ut)(X_), y = (ut)(Y_);                  \
        (void)sizeof(st);                               \
        if (e) RV_JUMP(poll);                           \
        RV_NEXT(2);                                     \
    }
#define RV_CBW(op, T, ST, X_, e, poll)                  \
    OP(op) {                                            \
        typedef T ut;                                   \
        typedef ST st;                                  \
        uint64_t w = pc[1];                             \
        ut x = (ut)(X_), y = (ut)pc[2];                 \
        (void)sizeof(st);                               \
        if (e) RV_JUMP(poll);                           \
        RV_NEXT(3);                                     \
    }
#define RV_D_IBR(n, e, p, T, ST)                               \
    RV_CB(p##n##_ss, T, ST, U(W0), U(W1), e, 0)                \
    RV_CB(p##n##_as, T, ST, a, U(W1), e, 0)                    \
    RV_CB(p##n##_sa, T, ST, U(W0), a, e, 0)                    \
    RV_CB(p##n##_si, T, ST, U(W0), (ST)(int16_t)W1, e, 0)      \
    RV_CB(p##n##_ai, T, ST, a, (ST)(int16_t)W1, e, 0)          \
    RV_CB(p##n##_ssl, T, ST, U(W0), U(W1), e, 1)               \
    RV_CB(p##n##_asl, T, ST, a, U(W1), e, 1)                   \
    RV_CB(p##n##_sal, T, ST, U(W0), a, e, 1)                   \
    RV_CB(p##n##_sil, T, ST, U(W0), (ST)(int16_t)W1, e, 1)     \
    RV_CB(p##n##_ail, T, ST, a, (ST)(int16_t)W1, e, 1)         \
    RV_CBW(p##n##_sw, T, ST, U(W0), e, 0)                      \
    RV_CBW(p##n##_aw, T, ST, a, e, 0)                          \
    RV_CBW(p##n##_swl, T, ST, U(W0), e, 1)                     \
    RV_CBW(p##n##_awl, T, ST, a, e, 1)
RV_INT_CMPS(RV_D_IBR, b_i32_, uint32_t, int32_t)
RV_INT_CMPS(RV_D_IBR, b_i64_, uint64_t, int64_t)

#define RV_T_i32 uint32_t
#define RV_T_i64 uint64_t
#define RV_T_i uint64_t
#define RV_T_f32 float
#define RV_T_f64 double
#define RV_GET_i32(i) ((uint32_t)U(i))
#define RV_GET_i64(i) (U(i))
#define RV_GET_f32(i) wasm__slot_f32(&fp[i])
#define RV_GET_f64(i) (fp[i].f64)
#define RV_ACC_i32 ((uint32_t)a)
#define RV_ACC_i64 a
#define RV_ACC_f32 sa
#define RV_ACC_f64 fa
#define RV_SET_i(i, v) U(i) = a = (v)
#define RV_SET_f32(i, v) do { sa = (v); wasm__slot_set_f32(&fp[i], sa); } while (0)
#define RV_SET_f64(i, v) fp[i].f64 = fa = (v)
#define RV_IMM_f32 rv_f32_of(WU)
#define RV_IMM_f64 rv_f64_of(pc[2])
#define RV_LEN_f32 2
#define RV_LEN_f64 3

#define RV_FB(op, c, dc, X_, Y_, len, ...)  \
    OP(op) {                                \
        uint64_t w = pc[1];                 \
        RV_T_##c x = (X_), y = (Y_);        \
        RV_T_##dc r;                        \
        __VA_ARGS__;                        \
        RV_SET_##dc(W0, r);                 \
        RV_NEXT(len);                       \
    }
#define RV_FB6(n, c, dc, ...)                                                       \
    RV_FB(n##_ss, c, dc, RV_GET_##c(W1), RV_GET_##c(W2), 2, __VA_ARGS__)            \
    RV_FB(n##_as, c, dc, RV_ACC_##c, RV_GET_##c(W2), 2, __VA_ARGS__)                \
    RV_FB(n##_sa, c, dc, RV_GET_##c(W1), RV_ACC_##c, 2, __VA_ARGS__)                \
    RV_FB(n##_si, c, dc, RV_GET_##c(W1), RV_IMM_##c, RV_LEN_##c, __VA_ARGS__)       \
    RV_FB(n##_ai, c, dc, RV_ACC_##c, RV_IMM_##c, RV_LEN_##c, __VA_ARGS__)           \
    RV_FB(n##_is, c, dc, RV_IMM_##c, RV_GET_##c(W1), RV_LEN_##c, __VA_ARGS__)
#define RV_D_F64BIN(n, c, stmt) RV_FB6(n, f64, f64, stmt)
#define RV_D_F32BIN(n, c, stmt) RV_FB6(n, f32, f32, stmt)
#define RV_D_F32CMP(n, e, u) RV_FB6(f32_##n, f32, i, r = (e))
#define RV_D_F64CMP(n, e, u) RV_FB6(f64_##n, f64, i, r = (e))
RV_F64_BINS(RV_D_F64BIN)
RV_F32_BINS(RV_D_F32BIN)
RV_FLT_CMPS(RV_D_F32CMP, 0)
RV_FLT_CMPS(RV_D_F64CMP, 0)

#define RV_FBR(op, c, X_, Y_, e, poll)      \
    OP(op) {                                \
        uint64_t w = pc[1];                 \
        RV_T_##c x = (X_), y = (Y_);        \
        if (e) RV_JUMP(poll);               \
        RV_NEXT(2);                         \
    }
#define RV_FBR6(n, c, e)                                             \
    RV_FBR(n##_ss, c, RV_GET_##c(W0), RV_GET_##c(W1), e, 0)          \
    RV_FBR(n##_as, c, RV_ACC_##c, RV_GET_##c(W1), e, 0)              \
    RV_FBR(n##_sa, c, RV_GET_##c(W0), RV_ACC_##c, e, 0)              \
    RV_FBR(n##_ssl, c, RV_GET_##c(W0), RV_GET_##c(W1), e, 1)         \
    RV_FBR(n##_asl, c, RV_ACC_##c, RV_GET_##c(W1), e, 1)             \
    RV_FBR(n##_sal, c, RV_GET_##c(W0), RV_ACC_##c, e, 1)
#define RV_D_F32BR(n, e, u) RV_FBR6(b_f32_##n##_nz, f32, (e)) RV_FBR6(b_f32_##n##_z, f32, !(e))
#define RV_D_F64BR(n, e, u) RV_FBR6(b_f64_##n##_nz, f64, (e)) RV_FBR6(b_f64_##n##_z, f64, !(e))
RV_FLT_CMPS(RV_D_F32BR, 0)
RV_FLT_CMPS(RV_D_F64BR, 0)

#define RV_UN(op, X_, sc, dc, ...)          \
    OP(op) {                                \
        uint64_t w = pc[1];                 \
        RV_T_##sc x = (X_);                 \
        RV_T_##dc r;                        \
        __VA_ARGS__;                        \
        RV_SET_##dc(W0, r);                 \
        RV_NEXT(2);                         \
    }
#define RV_D_UN(n, sc, dc, ...)                                  \
    RV_UN(n##_s, RV_GET_##sc(W1), sc, dc, __VA_ARGS__)           \
    RV_UN(n##_a, RV_ACC_##sc, sc, dc, __VA_ARGS__)
RV_UNS(RV_D_UN)

#define RV_OOB(c) if (RV_UNLIKELY(c)) RV_TRAP(WASM_ERR_OUT_OF_BOUNDS)
#define RV_EA_m32(b, n)  { uint64_t e_ = (uint64_t)(uint32_t)(b) + WU; RV_OOB(e_ + (n) > msize); p = mem + e_; }
#define RV_EA_m64(b, n)  { uint64_t e_ = (b); RV_OOB(e_ > msize - ((uint64_t)WU + (n))); p = mem + e_ + WU; }
#define RV_EA_m32c(b, n) { uint64_t e_ = (uint32_t)((uint32_t)(b) + WU); RV_OOB(e_ + (n) > msize); p = mem + e_; }
#define RV_EA_m64c(b, n) { uint64_t e_ = (b) + (uint64_t)WI; RV_OOB(e_ > msize - (n)); p = mem + e_; }
#define RV_EA_m64g(b, n)                                                                   \
    {                                                                                      \
        uint64_t b_ = (b), o_ = pc[2] + (n);                                               \
        RV_OOB(o_ < (n) || o_ > msize || b_ > msize - o_);                                 \
        p = mem + b_ + pc[2];                                                              \
    }
#define RV_EA_k(b, n) p = mem + WU;

#define RV_LD(op, b, mode, len, n, c, v)    \
    OP(op) {                                \
        uint64_t w = pc[1];                 \
        const uint8_t* p;                   \
        RV_EA_##mode(b, n)                  \
        RV_SET_##c(W0, v);                  \
        RV_NEXT(len);                       \
    }
#define RV_D_LD(name, n, c, v)                              \
    RV_LD(name##_m32_s, U(W1), m32, 2, n, c, v)             \
    RV_LD(name##_m32_a, a, m32, 2, n, c, v)                 \
    RV_LD(name##_m64_s, U(W1), m64, 2, n, c, v)             \
    RV_LD(name##_m64_a, a, m64, 2, n, c, v)                 \
    RV_LD(name##_m32c_s, U(W1), m32c, 2, n, c, v)           \
    RV_LD(name##_m32c_a, a, m32c, 2, n, c, v)               \
    RV_LD(name##_m64c_s, U(W1), m64c, 2, n, c, v)           \
    RV_LD(name##_m64c_a, a, m64c, 2, n, c, v)               \
    RV_LD(name##_m64g_s, U(W1), m64g, 3, n, c, v)           \
    RV_LD(name##_k, 0, k, 2, n, c, v)
RV_LOADS(RV_D_LD)

#define RV_ST(op, b, mode, len, n, T, V, stmt) \
    OP(op) {                                   \
        uint64_t w = pc[1];                    \
        uint8_t* p;                            \
        T v = (V);                             \
        RV_EA_##mode(b, n)                     \
        stmt;                                  \
        RV_NEXT(len);                          \
    }
#define RV_ST3(op, b, mode, len, n, stmt)                                                 \
    RV_ST(op##_s, b, mode, len, n, uint64_t, U(W1), stmt)                                 \
    RV_ST(op##_a, b, mode, len, n, uint64_t, a, stmt)                                     \
    RV_ST(op##_i, b, mode, len, n, uint64_t, (uint64_t)(int64_t)(int16_t)W1, stmt)
#define RV_D_ST(name, n, stmt)                      \
    RV_ST3(name##_m32_s, U(W0), m32, 2, n, stmt)    \
    RV_ST3(name##_m32_a, a, m32, 2, n, stmt)        \
    RV_ST3(name##_m64_s, U(W0), m64, 2, n, stmt)    \
    RV_ST3(name##_m64_a, a, m64, 2, n, stmt)        \
    RV_ST3(name##_m32c_s, U(W0), m32c, 2, n, stmt)  \
    RV_ST3(name##_m32c_a, a, m32c, 2, n, stmt)      \
    RV_ST3(name##_m64c_s, U(W0), m64c, 2, n, stmt)  \
    RV_ST3(name##_m64c_a, a, m64c, 2, n, stmt)      \
    RV_ST3(name##_m64g_s, U(W0), m64g, 3, n, stmt)  \
    RV_ST3(name##_k, 0, k, 2, n, stmt)
RV_STORES(RV_D_ST)
#define RV_D_STF(name, n, T, acc)                               \
    RV_ST(name##_m32_s, U(W0), m32, 2, n, T, acc, memcpy(p, &v, n))  \
    RV_ST(name##_m32_a, a, m32, 2, n, T, acc, memcpy(p, &v, n))      \
    RV_ST(name##_m64_s, U(W0), m64, 2, n, T, acc, memcpy(p, &v, n))  \
    RV_ST(name##_m64_a, a, m64, 2, n, T, acc, memcpy(p, &v, n))      \
    RV_ST(name##_m32c_s, U(W0), m32c, 2, n, T, acc, memcpy(p, &v, n)) \
    RV_ST(name##_m32c_a, a, m32c, 2, n, T, acc, memcpy(p, &v, n))    \
    RV_ST(name##_m64c_s, U(W0), m64c, 2, n, T, acc, memcpy(p, &v, n)) \
    RV_ST(name##_m64c_a, a, m64c, 2, n, T, acc, memcpy(p, &v, n))    \
    RV_ST(name##_m64g_s, U(W0), m64g, 3, n, T, acc, memcpy(p, &v, n)) \
    RV_ST(name##_k, 0, k, 2, n, T, acc, memcpy(p, &v, n))
RV_D_STF(st_f32, 4u, float, sa)
RV_D_STF(st_f64, 8u, double, fa)

#define RV_MADD(op, T, B, I, len, disp)                                   \
    OP(op) {                                                              \
        uint64_t w = pc[1];                                               \
        U(W0) = a = (T)((T)(B) + (T)(I) * (T)W3 + (T)(disp));             \
        RV_NEXT(len);                                                     \
    }
#define RV_MADD3(op, T, len, disp)               \
    RV_MADD(op##_ss, T, U(W1), U(W2), len, disp) \
    RV_MADD(op##_as, T, a, U(W2), len, disp)     \
    RV_MADD(op##_sa, T, U(W1), a, len, disp)
RV_MADD3(madd32, uint32_t, 2, 0)
RV_MADD3(madd64, uint64_t, 2, 0)
RV_MADD3(maddd32, uint32_t, 3, pc[2])
RV_MADD3(maddd64, uint64_t, 3, pc[2])

OP(gget32_add) { uint64_t w = pc[1]; U(W0) = a = *(const uint32_t*)(uintptr_t)pc[2] + WU; RV_NEXT(3); }
OP(gget64_add) { uint64_t w = pc[1]; U(W0) = a = *(const uint64_t*)(uintptr_t)pc[2] + (uint64_t)WI; RV_NEXT(3); }
RV_BR(b_tst_nz_s, (U(W0) & W1) != 0, 0)
RV_BR(b_tst_nz_a, (a & W1) != 0, 0)
RV_BR(b_tst_nz_sl, (U(W0) & W1) != 0, 1)
RV_BR(b_tst_nz_al, (a & W1) != 0, 1)
RV_BR(b_tst_z_s, (U(W0) & W1) == 0, 0)
RV_BR(b_tst_z_a, (a & W1) == 0, 0)
RV_BR(b_tst_z_sl, (U(W0) & W1) == 0, 1)
RV_BR(b_tst_z_al, (a & W1) == 0, 1)
OP(add32_brl) { uint64_t w = pc[1]; U(W0) = a = (uint32_t)(U(W0) + (uint64_t)(int64_t)(int16_t)W1); RV_JUMP(1); }
OP(add64_brl) { uint64_t w = pc[1]; U(W0) = a = U(W0) + (uint64_t)(int64_t)(int16_t)W1; RV_JUMP(1); }
OP(mov_br) { uint64_t w = pc[1]; U(W0) = a = U(W1); RV_JUMP(0); }
OP(const_br) { uint64_t w = pc[1]; U(W0) = a = (uint64_t)(int64_t)(int16_t)W1; RV_JUMP(0); }

/* pc[2] holds the signed constant in its lower half and the static offset in its upper half. */
#define RV_EA_x32(B, I, S, n)                                                              \
    {                                                                                      \
        uint64_t o_ = pc[2];                                                               \
        uint64_t e_ = (uint32_t)((uint32_t)(B) + (uint32_t)(I) * (uint32_t)(S) + (uint32_t)o_); \
        e_ += o_ >> 32;                                                                    \
        RV_OOB(e_ + (n) > msize);                                                          \
        p = mem + e_;                                                                      \
    }
#define RV_EA_x64(B, I, S, n)                                                              \
    {                                                                                      \
        uint64_t o_ = pc[2];                                                               \
        uint64_t e_ = (B) + (I) * (uint64_t)(S) + (uint64_t)(int64_t)(int32_t)(uint32_t)o_; \
        o_ >>= 32;                                                                         \
        RV_OOB(e_ > msize - (o_ + (n)));                                                   \
        p = mem + e_ + o_;                                                                 \
    }
#define RV_LDX(op, B, I, mode, n, c, v)     \
    OP(op) {                                \
        uint64_t w = pc[1];                 \
        const uint8_t* p;                   \
        RV_EA_##mode(B, I, W3, n)           \
        RV_SET_##c(W0, v);                  \
        RV_NEXT(3);                         \
    }
#define RV_D_LDX(name, n, c, v)                           \
    RV_LDX(name##_x32_ss, U(W1), U(W2), x32, n, c, v)     \
    RV_LDX(name##_x32_as, a, U(W2), x32, n, c, v)         \
    RV_LDX(name##_x32_sa, U(W1), a, x32, n, c, v)         \
    RV_LDX(name##_x64_ss, U(W1), U(W2), x64, n, c, v)     \
    RV_LDX(name##_x64_as, a, U(W2), x64, n, c, v)         \
    RV_LDX(name##_x64_sa, U(W1), a, x64, n, c, v)
RV_LOADS(RV_D_LDX)

#define RV_STX(op, B, I, mode, n, V, stmt)  \
    OP(op) {                                \
        uint64_t w = pc[1];                 \
        uint8_t* p;                         \
        uint64_t v = (V);                   \
        RV_EA_##mode(B, I, W3, n)           \
        stmt;                               \
        RV_NEXT(3);                         \
    }
#define RV_STX3(op, B, I, mode, n, stmt)                                           \
    RV_STX(op##_s, B, I, mode, n, U(W0), stmt)                                     \
    RV_STX(op##_a, B, I, mode, n, a, stmt)                                         \
    RV_STX(op##_i, B, I, mode, n, (uint64_t)(int64_t)(int16_t)W0, stmt)
#define RV_D_STX(name, n, stmt)                             \
    RV_STX3(name##_x32_ss, U(W1), U(W2), x32, n, stmt)      \
    RV_STX3(name##_x32_as, a, U(W2), x32, n, stmt)          \
    RV_STX3(name##_x32_sa, U(W1), a, x32, n, stmt)          \
    RV_STX3(name##_x64_ss, U(W1), U(W2), x64, n, stmt)      \
    RV_STX3(name##_x64_as, a, U(W2), x64, n, stmt)          \
    RV_STX3(name##_x64_sa, U(W1), a, x64, n, stmt)
RV_STORES(RV_D_STX)
