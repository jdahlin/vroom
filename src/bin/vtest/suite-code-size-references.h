/* Written by `vtest code-size --bless`. */
#ifndef VCC_BIN_VTEST_SUITE_CODE_SIZE_REFERENCES_H
#define VCC_BIN_VTEST_SUITE_CODE_SIZE_REFERENCES_H

#include "suite-code-size-data.h"

namespace vtest_suite::code_size
{

const auto REFERENCES = std::to_array<Reference>({
    {.name = "scanner",
     .counts = {14309, 1371, 297, 1968, 917, 714, 72, 0, 46}},
    {.name = "preparser",
     .counts = {18486, 1737, 1597, 2068, 774, 1170, 137, 0, 50}},
    {.name = "json-parser",
     .counts = {50298, 4207, 2242, 6765, 3018, 1659, 387, 0, 112}},
    {.name = "bytecode-generator",
     .counts = {35213, 4498, 3062, 2806, 1032, 3063, 121, 0, 102}},
    {.name = "scavenger",
     .counts = {24452, 3100, 1324, 2611, 980, 1485, 130, 0, 177}},
    {.name = "mark-compact",
     .counts = {65578, 11080, 2998, 6598, 2721, 4937, 522, 0, 503}},
    {.name = "factory",
     .counts = {37197, 5133, 1541, 4061, 1447, 2366, 236, 0, 225}},
    {.name = "js-objects",
     .counts = {22222, 2793, 1144, 2161, 796, 1211, 293, 0, 90}},
    {.name = "elements",
     .counts = {166432, 18717, 5124, 20289, 7698, 6133, 957, 0, 1441}},
    {.name = "runtime-object",
     .counts = {7578, 1047, 285, 761, 294, 474, 39, 0, 100}},
    {.name = "block-instrumentation-phase",
     .counts = {85581, 14574, 2064, 5990, 1927, 3827, 424, 1, 343}},
});

} // namespace vtest_suite::code_size

#endif
