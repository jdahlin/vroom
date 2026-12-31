/* conditions.cpp: the target's conditions (frontend/rust/conditions.h). */
module;

#include <array>
#include <string_view>

#include "frontend/rust/conditions.h"

module rust;

extern "C++" {

namespace rust
{

bool condition_holds(const ConditionTarget &target, std::string_view name,
                     std::string_view value)
{
    const bool is_arm =
        target.target != pp::PpLinuxX8664 && target.target != pp::PpWin64;
    if (name == "panic")
        return (value == "unwind") == target.unwinds &&
               (value == "unwind" || value == "abort");
    if (name == "fmt_debug") {
        static constexpr std::array<std::string_view, 3> names = {
            "full", "shallow", "none"};
        return value == names[static_cast<size_t>(target.debug_format)];
    }
    if (name == "target_endian")
        return value == "little";
    if (name == "target_pointer_width")
        return value == "64";
    if (name == "target_has_atomic" ||
        name == "target_has_atomic_primitive_alignment" ||
        name == "target_has_atomic_load_store")
        return value == "8" || value == "16" || value == "32" ||
               value == "64" || value == "ptr" ||
               (value == "128" && (target.target == pp::PpLinuxAarch64 ||
                                   target.target == pp::PpDarwin));
    if (name == "target_feature" && is_arm)
        return value == "neon";
    if (name == "target_feature")
        return value == "fxsr" || value == "sse" || value == "sse2" ||
               value == "x87";
    std::string_view arch = "x86_64", os = "linux", family = "unix",
                     vendor = "unknown", env = "gnu";
    if (is_arm)
        arch = "aarch64";
    if (target.is_msvc)
        env = "msvc";
    if (target.target == pp::PpWin64) {
        os = family = "windows";
        vendor = "pc";
    } else if (target.target == pp::PpDarwin) {
        os = "macos";
        vendor = "apple";
        env = "";
    }
    if (name == "target_arch")
        return value == arch;
    if (name == "target_os")
        return value == os;
    if (name == "target_family")
        return value == family;
    if (name == "target_vendor")
        return value == vendor;
    if (name == "target_env")
        return value == env;
    if (name == "target_abi")
        return value.empty();
    return false;
}

static void write(common::Buffer &text, std::string_view part)
{
    common::buffer_append(&text, part.data(), part.size());
}

void conditions_print(const ConditionTarget &target, bool has_debug_assertions,
                      common::Buffer &text)
{
    struct Asked {
        std::string_view name, value;
    };
    static constexpr auto all = std::to_array<Asked>({
        {.name = "panic", .value = "abort"},
        {.name = "panic", .value = "unwind"},
        {.name = "target_abi", .value = ""},
        {.name = "target_arch", .value = "aarch64"},
        {.name = "target_arch", .value = "x86_64"},
        {.name = "target_endian", .value = "little"},
        {.name = "target_env", .value = ""},
        {.name = "target_env", .value = "gnu"},
        {.name = "target_env", .value = "msvc"},
        {.name = "target_family", .value = "unix"},
        {.name = "target_family", .value = "windows"},
        {.name = "target_feature", .value = "fxsr"},
        {.name = "target_feature", .value = "neon"},
        {.name = "target_feature", .value = "sse"},
        {.name = "target_feature", .value = "sse2"},
        {.name = "target_has_atomic", .value = "128"},
        {.name = "target_has_atomic", .value = "16"},
        {.name = "target_has_atomic", .value = "32"},
        {.name = "target_has_atomic", .value = "64"},
        {.name = "target_has_atomic", .value = "8"},
        {.name = "target_has_atomic", .value = "ptr"},
        {.name = "target_os", .value = "linux"},
        {.name = "target_os", .value = "macos"},
        {.name = "target_os", .value = "windows"},
        {.name = "target_pointer_width", .value = "64"},
        {.name = "target_vendor", .value = "apple"},
        {.name = "target_vendor", .value = "pc"},
        {.name = "target_vendor", .value = "unknown"},
    });
    if (has_debug_assertions)
        write(text, "debug_assertions\n");
    for (const Asked &one : all) {
        if (!condition_holds(target, one.name, one.value))
            continue;
        write(text, one.name);
        write(text, "=\"");
        write(text, one.value);
        write(text, "\"\n");
    }
    if (condition_holds(target, "target_family", "unix"))
        write(text, "unix\n");
    else
        write(text, "windows\n");
}

} // namespace rust

} // extern "C++"
