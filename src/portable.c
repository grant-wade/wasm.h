#include "portable.h"
#include "module.h"
#include "runtime.h"
#include "internal/config.h"
#include <stdio.h>

static const char* wasm__feature_name(uint64_t flag) {
    switch (flag) {
        case WASM_FEATURE_SIGN_EXT:
            return "sign-extension operators";
        case WASM_FEATURE_NONTRAPPING_FMA:
            return "non-trapping float-to-int conversions";
        case WASM_FEATURE_MULTI_VALUE:
            return "multi-value";
        case WASM_FEATURE_MUTABLE_GLOBALS:
            return "mutable globals";
        case WASM_FEATURE_BULK_MEMORY:
            return "bulk memory";
        case WASM_FEATURE_REFERENCE_TYPES:
            return "reference types";
        case WASM_FEATURE_MULTI_MEMORY:
            return "multi-memory";
        case WASM_FEATURE_EXTENDED_CONST:
            return "extended const expressions";
        case WASM_FEATURE_TAIL_CALL:
            return "tail calls";
        case WASM_FEATURE_EXCEPTIONS:
            return "exceptions";
        case WASM_FEATURE_SIMD:
            return "SIMD";
        case WASM_FEATURE_GC:
            return "garbage collection";
        case WASM_FEATURE_MEMORY64:
            return "Memory64";
        case WASM_FEATURE_WIDE_ARITHMETIC:
            return "wide arithmetic";
        case WASM_FEATURE_CUSTOM_PAGE_SIZES:
            return "custom page sizes";
        case WASM_FEATURE_COMPACT_IMPORTS:
            return "compact imports";
        case WASM_FEATURE_THREADS:
            return "threads";
        case WASM_FEATURE_STACK_SWITCHING:
            return "stack switching";
        case WASM_FEATURE_CUSTOM_DESCRIPTORS:
            return "custom descriptors";
        default:
            return "unknown feature";
    }
}

WASM_PRIVATE wasm_error_t wasm__require_feature(wasm_module_t* mod, uint64_t flag) {
    mod->required_features |= flag;

    if ((mod->rt->features & flag) == 0) {
        WASM__SET_ERR(mod->rt, WASM_ERR_MALFORMED, "feature '%s' is disabled", wasm__feature_name(flag));
        return WASM_ERR_MALFORMED;
    }

    if ((flag & WASM_FEATURE_GC) != 0) {
        mod->required_features |= WASM_FEATURE_REFERENCE_TYPES;
        if ((mod->rt->features & WASM_FEATURE_REFERENCE_TYPES) == 0) {
            WASM__SET_ERR(mod->rt, WASM_ERR_MALFORMED,
                          "feature '%s' is disabled",
                          wasm__feature_name(WASM_FEATURE_REFERENCE_TYPES));
            return WASM_ERR_MALFORMED;
        }
    }

    if ((flag & WASM_FEATURE_STACK_SWITCHING) != 0) {
        wasm_error_t err = wasm__require_feature(mod, WASM_FEATURE_GC);

        if (err != WASM_OK) return err;
        return wasm__require_feature(mod, WASM_FEATURE_EXCEPTIONS);
    }
    if ((flag & WASM_FEATURE_CUSTOM_DESCRIPTORS) != 0) return wasm__require_feature(mod, WASM_FEATURE_GC);

    return WASM_OK;
}

WASM_PRIVATE int wasm__allow_tag_results(wasm_module_t* mod) {
    if ((mod->rt->features & WASM_FEATURE_STACK_SWITCHING) == 0) return 0;
    return wasm__require_feature(mod, WASM_FEATURE_STACK_SWITCHING) == WASM_OK;
}

WASM_PRIVATE wasm_error_t wasm__require_multi_table(wasm_module_t* mod) {
    if ((mod->rt->features & WASM_FEATURE_REFERENCE_TYPES) == 0) {
        WASM__SET_ERR(mod->rt, WASM_ERR_MALFORMED, "%s", "multiple tables");
        return WASM_ERR_MALFORMED;
    }

    mod->required_features |= WASM_FEATURE_REFERENCE_TYPES;
    return WASM_OK;
}

WASM_PRIVATE wasm_error_t wasm__require_multi_memory(wasm_module_t* mod) {
    if ((mod->rt->features & WASM_FEATURE_MULTI_MEMORY) == 0) {
        WASM__SET_ERR(mod->rt, WASM_ERR_MALFORMED, "%s", "multiple memories");
        return WASM_ERR_MALFORMED;
    }

    mod->required_features |= WASM_FEATURE_MULTI_MEMORY;
    return WASM_OK;
}
