/* compile-target.cpp: the target's processor and features (compile-target.h). */
#include "compile-target.h"

#include <algorithm>
#include <array>
#include <string.h>

#include "arch/a64/features.h"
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
            return x64::x86_cpu_features(row.name, &features);
    return false;
}

/* turns `bit` and what follows from it on or off, over what was said before */
static void x86_feature_set(CompileTarget &found, unsigned bit, bool is_on)
{
    x64::x86_feature_apply(&found.features, bit, is_on);
    const X86Features changed = x64::x86_feature_change(bit, is_on);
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
            !x64::x86_feature_has(x86_cli_valid, static_cast<unsigned>(bit)))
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
    x64::x86_features_finish(&found.features, found.disabled);
    return Status::Ok;
}

/* ---- A64 ---- */

struct A64Choice {
    uint32_t features = 0;
    uint8_t version = 80;
    bool is_real_time = false;
    std::optional<std::string_view> unknown;
};

/* (substr can throw) */
static std::string_view text_part(std::string_view text, size_t start,
                                  size_t end)
{
    text.remove_suffix(text.size() - std::min(end, text.size()));
    text.remove_prefix(std::min(start, text.size()));
    return text;
}

static bool is_same_name(std::string_view name, std::string_view given)
{
    if (name.size() != given.size())
        return false;
    for (size_t i = 0; i < name.size(); i++) {
        const char c = given[i];
        if (name[i] != (c >= 'A' && c <= 'Z' ? c - 'A' + 'a' : c))
            return false;
    }
    return true;
}

/* "armv8.2-a", and clang's other spellings "armv8.2a", "armv8a" and "armv8" */
static const a64::Architecture *a64_architecture_find(std::string_view given)
{
    for (const a64::Architecture &one : a64::architectures) {
        const size_t size = one.name.size();
        const std::string_view version = text_part(one.name, 0, size - 2);
        const bool is_first = one.version % 10 == 0 && !one.is_real_time;
        if (is_same_name(one.name, given) ||
            (is_first && is_same_name(version, given)) ||
            (given.size() == size - 1 &&
             is_same_name(version, text_part(given, 0, size - 2)) &&
             is_same_name(text_part(one.name, size - 1, size),
                          text_part(given, size - 2, size))))
            return &one;
    }
    return nullptr;
}

static const a64::Processor *a64_processor_find(std::string_view given)
{
    for (const a64::Processor &one : a64::processors)
        if (is_same_name(one.name, given))
            return &one;
    return nullptr;
}

static const a64::Extension *a64_extension_find(std::string_view given)
{
    for (const a64::Extension &one : a64::extensions)
        if (is_same_name(one.name, given) ||
            (!one.other_name.empty() && is_same_name(one.other_name, given)))
            return &one;
    return nullptr;
}

/* `name`: as -target-feature has it, "mte" for "memtag" */
static const a64::Extension *a64_feature_find(std::string_view name)
{
    for (const a64::Extension &one : a64::extensions)
        if (name == (one.feature.empty() ? one.name : one.feature))
            return &one;
    return nullptr;
}

/* What follows from an extension depends on the architecture in two places,
   and on the others there are in one (LLVM's AArch64TargetParser) */
static void a64_extension_apply(A64Choice &choice, const a64::Extension &one,
                                bool is_on)
{
    const bool is_crypto = one.name == "crypto";
    if (is_on) {
        choice.features |= one.on;
        const bool is_armv84 = choice.version >= 84 && !choice.is_real_time;
        if (is_crypto && is_armv84)
            choice.features |= a64::features_crypto;
        if ((one.on & a64::FeatureFp16) && is_armv84 && choice.version < 90)
            choice.features |= a64::FeatureFp16Fml;
        return;
    }
    const bool ends_crypto = (one.name == "aes" || one.name == "sha2") &&
                             (choice.features & one.off);
    choice.features &= ~(one.off | (ends_crypto ? a64::features_crypto : 0));
}

/* `given`: an architecture or a processor, and extensions behind it */
static A64Choice a64_choose(std::string_view given)
{
    A64Choice choice;
    const size_t end = given.find('+');
    const std::string_view base = text_part(given, 0, end);
    const a64::Architecture *architecture = a64_architecture_find(base);
    if (!architecture) {
        const a64::Processor *processor = a64_processor_find(base);
        if (!processor) {
            choice.unknown = base;
            return choice;
        }
        architecture = a64_architecture_find(processor->architecture);
        choice.features = processor->more;
    }
    choice.features |= architecture->features;
    choice.version = architecture->version;
    choice.is_real_time = architecture->is_real_time;
    for (size_t at = end; at != given.npos;) {
        const size_t next = given.find('+', at + 1);
        const std::string_view word = text_part(given, at, next);
        std::string_view name = text_part(word, 1, word.size());
        const bool is_off =
            name.size() > 2 && is_same_name("no", text_part(name, 0, 2));
        if (is_off)
            name.remove_prefix(2);
        const a64::Extension *extension = a64_extension_find(name);
        /* (clang takes "armv8-a+") */
        if (!extension && !name.empty()) {
            choice.unknown = word;
            return choice;
        }
        if (extension)
            a64_extension_apply(choice, *extension, !is_off);
        at = next;
    }
    return choice;
}

std::optional<std::string_view> a64_name_unknown(ProcessorName kind,
                                                 std::string_view name)
{
    const std::string_view base = text_part(name, 0, name.find('+'));
    if (kind == ProcessorName::Tuning)
        return a64_processor_find(name) ? std::nullopt : std::optional(name);
    if ((kind == ProcessorName::Architecture) !=
        (a64_architecture_find(base) != nullptr))
        return base;
    return a64_choose(name).unknown;
}

static Status a64_find(CompileTarget &found, bool general_registers_only,
                       Diagnostics &diagnostics)
{
    std::string_view cpu = found.target.cpu;
    if (cpu.empty())
        cpu = found.is_darwin() ? "apple-m1" : "generic";
    A64Choice choice = a64_choose(cpu);
    if (choice.unknown)
        return refuse(diagnostics, Status::Failed, "unsupported-by-target",
                      {"unknown processor", ": '", *choice.unknown, "'"});
    if (general_registers_only)
        a64_extension_apply(choice, *a64_extension_find("fp"), false);
    for (const std::string_view word : found.target.features) {
        std::string_view name = word;
        name.remove_prefix(!name.empty());
        const a64::Extension *extension = a64_feature_find(name);
        if (!extension)
            return refuse(diagnostics, Status::Failed, "unsupported-by-target",
                          {"unknown processor feature", ": '", word, "'"});
        a64_extension_apply(choice, *extension, word.starts_with('+'));
    }
    /* (every Mac has them, whatever the command says) */
    if (found.is_darwin())
        choice.features |= a64::FeatureAtomics;
    found.a64_features = choice.features;
    found.a64_version = choice.version;
    found.a64_is_real_time = choice.is_real_time;
    return Status::Ok;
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
               x64::x86_feature_has(x86_cli_valid, static_cast<unsigned>(bit));
    }
    case Architecture::Wasm32:
    case Architecture::Wasm64:
        return wasm_feature_of(name) != nullptr;
    case Architecture::A64:
        return a64_feature_find(name) != nullptr;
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
    return a64_find(found, general_registers_only, diagnostics);
}

} // namespace vroom
