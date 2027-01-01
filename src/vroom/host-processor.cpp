/* host-processor.cpp: the host's processor by its own word (host-processor.h). */
#include "vroom/host-processor.h"

#include "arch/a64/features.h"
#include "common/vector.h"
#include "port/a64native.h"
#include "port/x86native.h"

namespace vroom
{

/* The newest architecture all of which is there, and the extensions beyond it:
   some features have no extension's name, and are left out alone */
HostProcessor a64_processor_of(uint32_t features, Storage &storage)
{
    const a64::Architecture *best = nullptr;
    for (const a64::Architecture &one : a64::architectures)
        if (!one.is_real_time && one.version < 90 &&
            (one.features & ~features) == 0)
            best = &one;
    if (!best)
        return {};
    uint32_t has = best->features;
    std::string_view cpu = best->name;
    for (const a64::Extension &one : a64::extensions) {
        /* (its own name alone: sve and crypto bring others' features) */
        const uint32_t own = one.on & one.off;
        if (!own || (own & ~features) || !(own & ~has) ||
            one.name == "crypto") /* (SM4 as well from Armv8.4) */
            continue;
        cpu = storage.text_join({cpu, "+", one.name});
        has |= one.on;
    }
    return {.architecture = Architecture::A64, .cpu = cpu, .tuning = "generic"};
}

HostProcessor host_processor_find(Storage &storage)
{
    if (const uint32_t features = port::a64_native_features())
        return a64_processor_of(features, storage);
    X86Features has = {}, lacks = {};
    const char *name = "";
    if (!port::x86_native_features(&has, &lacks, &name))
        return {};
    common::Owned<common::vector<std::string_view>> features;
    for (const unsigned bit : port::x86_native_known) {
        if (!x64::x86_feature_has(x86_cli_valid, bit))
            continue;
        if (x64::x86_feature_has(has, bit))
            features.push_back(
                storage.text_join({"+", x86_feature_names[bit]}));
        else if (x64::x86_feature_has(lacks, bit))
            features.push_back(
                storage.text_join({"-", x86_feature_names[bit]}));
    }
    if (!*name) /* a processor newer than LLVM */
        name = "x86-64";
    return {.architecture = Architecture::X64,
            .cpu = name,
            .tuning = name,
            .features = storage.array_copy<std::string_view>(features)};
}

} // namespace vroom
