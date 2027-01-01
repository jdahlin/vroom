/*
 * compile-target.h: a job's Target as the front ends and code generators ask it.
 *
 * Purpose: the processor's and features' names looked up once, before any
 * layer runs, so that a wrong name is an error of the job and the predefined
 * macros and the generated code go by the same answer.
 * Boundary: facts of the target alone; what a job chose is in its options.
 */
#ifndef VCC_VROOM_COMPILE_TARGET_H
#define VCC_VROOM_COMPILE_TARGET_H

#include <stdint.h>
#include <string_view>

#include "arch/x64/tuning.h"
#include "arch/x64/x86features.h"
#include "vroom/diagnostic.h"
#include "vroom/options.h"

namespace vroom
{

struct CompileTarget {
    Target target;
    int preprocessor_target = 0; /* pp::PpLinuxX8664 and the others */
    const char *triple = "";     /* as clang writes it */

    /* x86-64: the features there are; those turned off; those before what
       follows from others is added; those a command turned on and off */
    X86Features features = {}, disabled = {}, raw = {}, on = {}, off = {};
    std::string_view cpu = "x86-64";
    x64::Tuning tuning = x64::generic_tuning;

    uint32_t wasm_features = 0; /* wasm::Feature bits */
    uint32_t a64_features = 0;  /* a64::Feature bits */
    uint8_t a64_version = 80;   /* the architecture's: 82 is Armv8.2 */
    bool a64_is_real_time = false;

    bool is_x64() const
    {
        return target.architecture == Architecture::X64;
    }
    bool is_a64() const
    {
        return target.architecture == Architecture::A64;
    }
    bool is_wasm() const
    {
        return target.architecture == Architecture::Wasm32 ||
               target.architecture == Architecture::Wasm64;
    }
    bool is_darwin() const
    {
        return target.system == System::Darwin;
    }
    bool is_windows() const
    {
        return target.system == System::Windows;
    }
    bool is_microsoft() const
    {
        return target.abi == Abi::Microsoft;
    }
    bool has(unsigned x86_feature) const
    {
        return x64::x86_feature_has(features, x86_feature);
    }
};

/* `general_registers_only`: without the vector and x87 registers' features.
   Not Ok: a name is not known, or nothing can compile for the target */
[[nodiscard]] Status compile_target_find(const Target &target,
                                         bool general_registers_only,
                                         CompileTarget &found,
                                         Diagnostics &diagnostics);

} // namespace vroom
#endif
