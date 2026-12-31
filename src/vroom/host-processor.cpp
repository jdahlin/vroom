/* host-processor.cpp: the host's processor by its own word (host-processor.h). */
#include "vroom/host-processor.h"

#include "common/vector.h"
#include "port/x86native.h"

namespace vroom
{

HostProcessor host_processor_find(Storage &storage)
{
    X86Features has = {}, lacks = {};
    const char *name = "";
    if (!port::x86_native_features(&has, &lacks, &name))
        return {};
    common::Owned<common::vector<std::string_view>> features;
    for (const unsigned bit : port::x86_native_known) {
        if (!x86_feature_has(x86_cli_valid, bit))
            continue;
        if (x86_feature_has(has, bit))
            features.push_back(
                storage.text_join({"+", x86_feature_names[bit]}));
        else if (x86_feature_has(lacks, bit))
            features.push_back(
                storage.text_join({"-", x86_feature_names[bit]}));
    }
    return {.architecture = Architecture::X64,
            .cpu = *name ? name : "x86-64", /* (a processor newer than LLVM) */
            .features = storage.array_copy<std::string_view>(features)};
}

} // namespace vroom
