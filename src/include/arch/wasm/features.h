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

/* the features, a bit each */
inline constexpr uint32_t FeatureAtomics = 1u << 0;
inline constexpr uint32_t FeatureBulkMemory = 1u << 1;
inline constexpr uint32_t FeatureBulkMemoryOpt = 1u << 2;
inline constexpr uint32_t FeatureCallIndirectOverlong = 1u << 3;
inline constexpr uint32_t FeatureExceptionHandling = 1u << 4;
inline constexpr uint32_t FeatureExtendedConst = 1u << 5;
inline constexpr uint32_t FeatureFp16 = 1u << 6;
inline constexpr uint32_t FeatureGc = 1u << 7;
inline constexpr uint32_t FeatureMultimemory = 1u << 8;
inline constexpr uint32_t FeatureMultivalue = 1u << 9;
inline constexpr uint32_t FeatureMutableGlobals = 1u << 10;
inline constexpr uint32_t FeatureNontrappingFptoint = 1u << 11;
inline constexpr uint32_t FeatureReferenceTypes = 1u << 12;
inline constexpr uint32_t FeatureRelaxedSimd = 1u << 13;
inline constexpr uint32_t FeatureSignExt = 1u << 14;
inline constexpr uint32_t FeatureSimd128 = 1u << 15;
inline constexpr uint32_t FeatureTailCall = 1u << 16;
inline constexpr uint32_t FeatureWideArithmetic = 1u << 17;
inline constexpr uint32_t FeatureRelaxedAtomics = 1u << 18;
inline constexpr uint32_t FeatureCompactImports = 1u << 19;

struct FeatureName {
    const char *name;  /* as in -mNAME and the target_features section */
    const char *macro; /* __wasm_MACRO__ */
    uint32_t bit;
    uint32_t implies;    /* -mNAME also turns these on */
    uint32_t implied_by; /* -mno-NAME also turns these off */
};

inline constexpr auto feature_names = std::to_array<FeatureName>({
    {.name = "atomics",
     .macro = "atomics",
     .bit = FeatureAtomics,
     .implies = 0,
     .implied_by = FeatureRelaxedAtomics},
    {.name = "bulk-memory",
     .macro = "bulk_memory",
     .bit = FeatureBulkMemory,
     .implies = FeatureBulkMemoryOpt,
     .implied_by = 0},
    {.name = "bulk-memory-opt",
     .macro = "bulk_memory_opt",
     .bit = FeatureBulkMemoryOpt,
     .implies = 0,
     .implied_by = FeatureBulkMemory},
    {.name = "call-indirect-overlong",
     .macro = "call_indirect_overlong",
     .bit = FeatureCallIndirectOverlong,
     .implies = 0,
     .implied_by = FeatureReferenceTypes},
    {.name = "compact-imports",
     .macro = "compact_imports",
     .bit = FeatureCompactImports,
     .implies = 0,
     .implied_by = 0},
    {.name = "exception-handling",
     .macro = "exception_handling",
     .bit = FeatureExceptionHandling,
     .implies = 0,
     .implied_by = 0},
    {.name = "extended-const",
     .macro = "extended_const",
     .bit = FeatureExtendedConst,
     .implies = 0,
     .implied_by = 0},
    {.name = "fp16",
     .macro = "fp16",
     .bit = FeatureFp16,
     .implies = FeatureSimd128,
     .implied_by = 0},
    {.name = "gc",
     .macro = "gc",
     .bit = FeatureGc,
     .implies = FeatureReferenceTypes | FeatureCallIndirectOverlong,
     .implied_by = 0},
    {.name = "multimemory",
     .macro = "multimemory",
     .bit = FeatureMultimemory,
     .implies = 0,
     .implied_by = 0},
    {.name = "multivalue",
     .macro = "multivalue",
     .bit = FeatureMultivalue,
     .implies = 0,
     .implied_by = 0},
    {.name = "mutable-globals",
     .macro = "mutable_globals",
     .bit = FeatureMutableGlobals,
     .implies = 0,
     .implied_by = 0},
    {.name = "nontrapping-fptoint",
     .macro = "nontrapping_fptoint",
     .bit = FeatureNontrappingFptoint,
     .implies = 0,
     .implied_by = 0},
    {.name = "reference-types",
     .macro = "reference_types",
     .bit = FeatureReferenceTypes,
     .implies = FeatureCallIndirectOverlong,
     .implied_by = FeatureGc},
    {.name = "relaxed-atomics",
     .macro = "relaxed_atomics",
     .bit = FeatureRelaxedAtomics,
     .implies = FeatureAtomics,
     .implied_by = 0},
    {.name = "relaxed-simd",
     .macro = "relaxed_simd",
     .bit = FeatureRelaxedSimd,
     .implies = FeatureSimd128,
     .implied_by = 0},
    {.name = "sign-ext",
     .macro = "sign_ext",
     .bit = FeatureSignExt,
     .implies = 0,
     .implied_by = 0},
    {.name = "simd128",
     .macro = "simd128",
     .bit = FeatureSimd128,
     .implies = 0,
     .implied_by = FeatureRelaxedSimd | FeatureFp16},
    {.name = "tail-call",
     .macro = "tail_call",
     .bit = FeatureTailCall,
     .implies = 0,
     .implied_by = 0},
    {.name = "wide-arithmetic",
     .macro = "wide_arithmetic",
     .bit = FeatureWideArithmetic,
     .implies = 0,
     .implied_by = 0},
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

/* the -mNAME of one feature */
constexpr const char *feature_name(uint32_t bit)
{
    for (const FeatureName &row : feature_names)
        if (row.bit == bit)
            return row.name;
    return "";
}

} // namespace wasm

#endif
