/*
 * features.h: WebAssembly's target features (clang's -mNAME / -mno-NAME and
 * -mcpu=), one bit each.  The driver parses the command line into a mask
 * (driver/target-wasm.cpp), the preprocessor gets `__wasm_NAME__` for each
 * bit set, the code generator asks the mask before it uses an instruction of
 * a feature, and the object carries the mask in its `target_features`
 * section, which the linker checks (doc/PLAN-wasm.md).
 *
 * The CPU sets are clang 23's (WebAssembly.cpp, setSIMDLevel and
 * initFeatureMap): `generic` is the default.
 */
#ifndef VCC_ARCH_WASM_FEATURES_H
#define VCC_ARCH_WASM_FEATURES_H

#include <array>
#include <cstdint>

namespace wasm
{

enum Feature : uint32_t {
    FeatureAtomics = 1u << 0,
    FeatureBulkMemory = 1u << 1,
    FeatureBulkMemoryOpt = 1u << 2,
    FeatureCallIndirectOverlong = 1u << 3,
    FeatureExceptionHandling = 1u << 4,
    FeatureExtendedConst = 1u << 5,
    FeatureFp16 = 1u << 6,
    FeatureGc = 1u << 7,
    FeatureMultimemory = 1u << 8,
    FeatureMultivalue = 1u << 9,
    FeatureMutableGlobals = 1u << 10,
    FeatureNontrappingFptoint = 1u << 11,
    FeatureReferenceTypes = 1u << 12,
    FeatureRelaxedSimd = 1u << 13,
    FeatureSignExt = 1u << 14,
    FeatureSimd128 = 1u << 15,
    FeatureTailCall = 1u << 16,
    FeatureWideArithmetic = 1u << 17,
    FeatureRelaxedAtomics = 1u << 18,
    FeatureCompactImports = 1u << 19,
};

struct FeatureName {
    const char *name;  /* as in -mNAME and the target_features section */
    const char *macro; /* __wasm_MACRO__ */
    uint32_t bit;
    uint32_t implies;    /* -mNAME also turns these on */
    uint32_t implied_by; /* -mno-NAME also turns these off */
};

inline constexpr auto feature_names = std::to_array<FeatureName>({
    {"atomics", "atomics", FeatureAtomics, 0, FeatureRelaxedAtomics},
    {"bulk-memory", "bulk_memory", FeatureBulkMemory, FeatureBulkMemoryOpt, 0},
    {"bulk-memory-opt", "bulk_memory_opt", FeatureBulkMemoryOpt, 0,
     FeatureBulkMemory},
    {"call-indirect-overlong", "call_indirect_overlong",
     FeatureCallIndirectOverlong, 0, FeatureReferenceTypes},
    {"compact-imports", "compact_imports", FeatureCompactImports, 0, 0},
    {"exception-handling", "exception_handling", FeatureExceptionHandling, 0,
     0},
    {"extended-const", "extended_const", FeatureExtendedConst, 0, 0},
    {"fp16", "fp16", FeatureFp16, FeatureSimd128, 0},
    {"gc", "gc", FeatureGc, FeatureReferenceTypes | FeatureCallIndirectOverlong,
     0},
    {"multimemory", "multimemory", FeatureMultimemory, 0, 0},
    {"multivalue", "multivalue", FeatureMultivalue, 0, 0},
    {"mutable-globals", "mutable_globals", FeatureMutableGlobals, 0, 0},
    {"nontrapping-fptoint", "nontrapping_fptoint", FeatureNontrappingFptoint, 0,
     0},
    {"reference-types", "reference_types", FeatureReferenceTypes,
     FeatureCallIndirectOverlong, FeatureGc},
    {"relaxed-atomics", "relaxed_atomics", FeatureRelaxedAtomics,
     FeatureAtomics, 0},
    {"relaxed-simd", "relaxed_simd", FeatureRelaxedSimd, FeatureSimd128, 0},
    {"sign-ext", "sign_ext", FeatureSignExt, 0, 0},
    {"simd128", "simd128", FeatureSimd128, 0, FeatureRelaxedSimd | FeatureFp16},
    {"tail-call", "tail_call", FeatureTailCall, 0, 0},
    {"wide-arithmetic", "wide_arithmetic", FeatureWideArithmetic, 0, 0},
});

/* -mcpu=generic, the default */
inline constexpr uint32_t features_generic =
    FeatureBulkMemory | FeatureBulkMemoryOpt | FeatureCallIndirectOverlong |
    FeatureMultivalue | FeatureMutableGlobals | FeatureNontrappingFptoint |
    FeatureReferenceTypes | FeatureSignExt;
/* -mcpu=lime1 */
inline constexpr uint32_t features_lime1 =
    FeatureBulkMemoryOpt | FeatureCallIndirectOverlong | FeatureExtendedConst |
    FeatureMultivalue | FeatureMutableGlobals | FeatureNontrappingFptoint |
    FeatureSignExt;
/* -mcpu=bleeding-edge */
inline constexpr uint32_t features_bleeding_edge =
    features_generic | FeatureAtomics | FeatureExceptionHandling |
    FeatureExtendedConst | FeatureFp16 | FeatureGc | FeatureMultimemory |
    FeatureRelaxedAtomics | FeatureRelaxedSimd | FeatureSimd128 |
    FeatureTailCall | FeatureWideArithmetic;

} // namespace wasm

#endif
