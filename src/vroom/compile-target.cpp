/* compile-target.cpp: the target's processor and features (compile-target.h). */
#include "compile-target.h"

#include <array>
#include <string.h>

#include "arch/wasm/features.h"
#include "frontend/pp/pp.h"

namespace vroom
{

/* what the front ends have for an architecture and its system */
struct TargetRow {
    Architecture architecture = Architecture::X64;
    System system = System::Linux;
    Abi abi = Abi::Itanium;
    CLibrary c_library = CLibrary::Gnu;
    int preprocessor_target = 0;
    const char *triple = "";
};
static constexpr auto target_rows = std::to_array<TargetRow>({
    {.preprocessor_target = pp::PpLinuxX8664,
     .triple = "x86_64-unknown-linux-gnu"},
    {.c_library = CLibrary::Musl,
     .preprocessor_target = pp::PpLinuxX8664,
     .triple = "x86_64-unknown-linux-musl"},
    {.architecture = Architecture::A64,
     .preprocessor_target = pp::PpLinuxAarch64,
     .triple = "aarch64-unknown-linux-gnu"},
    {.architecture = Architecture::A64,
     .c_library = CLibrary::Musl,
     .preprocessor_target = pp::PpLinuxAarch64,
     .triple = "aarch64-unknown-linux-musl"},
    {.system = System::None,
     .preprocessor_target = pp::PpLinuxX8664,
     .triple = "x86_64-unknown-none-elf"},
    {.architecture = Architecture::A64,
     .system = System::None,
     .preprocessor_target = pp::PpLinuxAarch64,
     .triple = "aarch64-unknown-none-elf"},
    {.architecture = Architecture::A64,
     .system = System::Darwin,
     .preprocessor_target = pp::PpDarwin,
     .triple = "arm64-apple-darwin"},
    {.system = System::Windows,
     .preprocessor_target = pp::PpWin64,
     .triple = "x86_64-w64-windows-gnu"},
    {.system = System::Windows,
     .abi = Abi::Microsoft,
     .preprocessor_target = pp::PpWin64,
     .triple = "x86_64-pc-windows-msvc"},
    {.architecture = Architecture::A64,
     .system = System::Windows,
     .abi = Abi::Microsoft,
     .preprocessor_target = pp::PpWinArm64,
     .triple = "aarch64-pc-windows-msvc"},
    {.architecture = Architecture::Wasm32,
     .system = System::Emscripten,
     .preprocessor_target = pp::PpWasm32,
     .triple = "wasm32-unknown-emscripten"},
    {.architecture = Architecture::Wasm64,
     .system = System::Emscripten,
     .preprocessor_target = pp::PpWasm64,
     .triple = "wasm64-unknown-emscripten"},
    {.architecture = Architecture::Wasm32,
     .system = System::Wasi,
     .preprocessor_target = pp::PpWasm32,
     .triple = "wasm32-unknown-wasi"},
    {.architecture = Architecture::Wasm64,
     .system = System::Wasi,
     .preprocessor_target = pp::PpWasm64,
     .triple = "wasm64-unknown-wasi"},
    {.architecture = Architecture::Wasm32,
     .system = System::None,
     .preprocessor_target = pp::PpWasm32,
     .triple = "wasm32-unknown-unknown"},
    {.architecture = Architecture::Wasm64,
     .system = System::None,
     .preprocessor_target = pp::PpWasm64,
     .triple = "wasm64-unknown-unknown"},
});

/* ---- x86-64 ---- */

static int x86_feature_of(std::string_view name)
{
    for (unsigned i = 0; i < X86_FEATURE_COUNT; i++)
        if (name == x86_feature_names[i])
            return static_cast<int>(i);
    return -1;
}

static bool x86_cpu_find(std::string_view name, X86Features &features)
{
    for (const auto &row : x86_cpus)
        if (name == row.name)
            return x86_cpu_features(row.name, &features);
    return false;
}

/* turns `bit` and what follows from it on or off, over what was said before */
static void x86_feature_set(CompileTarget &found, unsigned bit, bool is_on)
{
    x86_feature_apply(&found.features, bit, is_on);
    const X86Features changed = x86_feature_change(bit, is_on);
    X86Features &more = is_on ? found.on : found.off;
    X86Features &less = is_on ? found.off : found.on;
    for (unsigned word = 0; word < X86_FEATURE_WORDS; word++) {
        more.bits[word] |= changed.bits[word];
        less.bits[word] &= ~changed.bits[word];
    }
    x64::feature_mark(&found.disabled, bit, !is_on);
}

/* a later word of the same feature takes this one's place: what it would have
   brought along is not left behind (clang) */
static bool is_said_again(common::VspanRange<const std::string_view> features,
                          uint32_t at)
{
    std::string_view name = features[at];
    name.remove_prefix(1);
    for (uint32_t i = at + 1; i < features.size(); i++)
        if (features[i].size() == name.size() + 1 &&
            features[i].ends_with(name))
            return true;
    return false;
}

static Status x64_find(CompileTarget &found, bool general_registers_only,
                       Diagnostics &diagnostics)
{
    const Target &target = found.target;
    if (!target.cpu.empty())
        found.cpu = target.cpu;
    if (!x86_cpu_find(found.cpu, found.features))
        return refuse(diagnostics, Status::Failed, "unsupported-by-target",
                      {"unknown processor", ": '", found.cpu, "'"});
    const std::string_view tuning =
        target.tuning.empty() ? found.cpu : target.tuning;
    X86Features unused = {};
    if (tuning != "generic" && !x86_cpu_find(tuning, unused))
        return refuse(diagnostics, Status::Failed, "unsupported-by-target",
                      {"unknown processor to tune for", ": '", tuning, "'"});
    found.tuning = x64::tuning_of(tuning);
    if (target.vector_bits)
        found.tuning.loop_vector_bytes = target.vector_bits >= 512   ? 64
                                         : target.vector_bits >= 256 ? 32
                                                                     : 16;

    for (uint32_t i = 0; i < target.features.size(); i++) {
        const std::string_view word = target.features[i];
        std::string_view name = word;
        name.remove_prefix(!name.empty());
        const int bit = x86_feature_of(name);
        if (bit < 0 ||
            !x86_feature_has(x86_cli_valid, static_cast<unsigned>(bit)))
            return refuse(diagnostics, Status::Failed, "unsupported-by-target",
                          {"unknown processor feature", ": '", word, "'"});
        if (!is_said_again(target.features, i))
            x86_feature_set(found, static_cast<unsigned>(bit),
                            word.starts_with('+'));
    }
    if (general_registers_only) {
        x86_feature_set(found, X86_FEATURE_X87, false);
        x86_feature_set(found, X86_FEATURE_MMX, false);
        x86_feature_set(found, X86_FEATURE_SSE, false);
    }
    found.raw = found.features;
    x86_features_finish(&found.features, found.disabled);
    return Status::Ok;
}

/* ---- A64 ---- */

/* `architecture` "armv8.1-a" and later have the atomic instructions; a
   processor has them unless it is one of the first */
static bool a64_has_atomics(std::string_view cpu)
{
    static constexpr auto first_processors = std::to_array<std::string_view>(
        {"generic",    "cortex-a35",  "cortex-a53",  "cortex-a57",
         "cortex-a72", "cortex-a73",  "thunderx",    "thunderxt88",
         "xgene1",     "exynos-m3",   "cyclone",     "apple-a7",
         "apple-a8",   "apple-a9",    "apple-a10",   "falkor",
         "kryo",       "thunderxt81", "thunderxt83", "cortex-r82"});
    const size_t plus = cpu.find('+');
    std::string_view base = cpu;
    if (plus != cpu.npos)
        base.remove_suffix(cpu.size() - plus);

    bool has = false;
    if (base.starts_with("armv")) {
        has = base.starts_with("armv8.") || base.starts_with("armv9");
    } else if (!base.empty()) {
        has = true;
        for (const std::string_view first : first_processors)
            has = has && base != first;
    }
    /* "+lse", "+nolse": the last one wins */
    const std::string_view given = cpu;
    const size_t on = given.rfind("+lse"), off = given.rfind("+nolse");
    if (on != given.npos && (off == given.npos || on > off))
        return true;
    return has && off == given.npos;
}

/* ---- WebAssembly ---- */

static const wasm::FeatureName *wasm_feature_of(std::string_view name)
{
    for (const wasm::FeatureName &feature : wasm::feature_names)
        if (name == feature.name)
            return &feature;
    return nullptr;
}

static Status wasm_find(CompileTarget &found, Diagnostics &diagnostics)
{
    const std::string_view cpu = found.target.cpu;
    if (cpu.empty() || cpu == "generic")
        found.wasm_features = wasm::features_generic;
    else if (cpu == "mvp")
        found.wasm_features = 0;
    else if (cpu == "lime1")
        found.wasm_features = wasm::features_lime1;
    else if (cpu == "bleeding-edge")
        found.wasm_features = wasm::features_bleeding_edge;
    else
        return refuse(diagnostics, Status::Failed, "unsupported-by-target",
                      {"unknown processor", ": '", cpu, "'"});
    for (const std::string_view word : found.target.features) {
        std::string_view name = word;
        name.remove_prefix(!name.empty());
        const wasm::FeatureName *feature = wasm_feature_of(name);
        if (!feature)
            return refuse(diagnostics, Status::Failed, "unsupported-by-target",
                          {"unknown processor feature", ": '", word, "'"});
        if (word.starts_with('+'))
            found.wasm_features |= feature->bit | feature->implies;
        else
            found.wasm_features &= ~(feature->bit | feature->implied_by);
    }
    return Status::Ok;
}

bool processor_feature_known(Architecture architecture, std::string_view name)
{
    switch (architecture) {
    case Architecture::X64: {
        const int bit = x86_feature_of(name);
        return bit >= 0 &&
               x86_feature_has(x86_cli_valid, static_cast<unsigned>(bit));
    }
    case Architecture::Wasm32:
    case Architecture::Wasm64:
        return wasm_feature_of(name) != nullptr;
    case Architecture::A64:
        break;
    }
    return false;
}

Status compile_target_find(const Target &target, bool general_registers_only,
                           CompileTarget &found, Diagnostics &diagnostics)
{
    found = {.target = target};
    const TargetRow *row = nullptr;
    for (const TargetRow &one : target_rows)
        if (one.architecture == target.architecture &&
            one.system == target.system && one.abi == target.abi &&
            (target.system != System::Linux ||
             one.c_library == target.c_library))
            row = &one;
    if (!row) {
        diagnostics.add({.severity = Severity::Error,
                         .id = "unsupported-by-target",
                         .message = "nothing generates code for the target"});
        return Status::Failed;
    }
    found.preprocessor_target = row->preprocessor_target;
    found.triple = row->triple;
    if (found.is_x64())
        return x64_find(found, general_registers_only, diagnostics);
    if (found.is_wasm())
        return wasm_find(found, diagnostics);
    found.atomics_a64 = found.is_darwin() || a64_has_atomics(target.cpu);
    return Status::Ok;
}

} // namespace vroom
