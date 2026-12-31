/*
 * host-processor.h: the processor vroom runs on, for a command's "native".
 * Nothing else asks: a Target never follows from the machine by itself.
 */
#ifndef VCC_VROOM_HOST_PROCESSOR_H
#define VCC_VROOM_HOST_PROCESSOR_H

#include <string_view>

#include "common/span.h"
#include "vroom/options.h"
#include "vroom/storage.h"

namespace vroom
{

/* in the words of Target */
struct HostProcessor {
    Architecture architecture = Architecture::X64;
    std::string_view cpu; /* empty: it could not be asked */
    std::string_view tuning;
    /* what it has beyond `cpu`, "+avx2", and what it lacks or its system does
       not save, "-avx512f" */
    common::VspanRange<const std::string_view> features;
};

[[nodiscard]] HostProcessor host_processor_find(Storage &storage);
/* an arm64 processor that has these features (a64::Feature bits) */
[[nodiscard]] HostProcessor a64_processor_of(uint32_t features,
                                             Storage &storage);

} // namespace vroom
#endif
