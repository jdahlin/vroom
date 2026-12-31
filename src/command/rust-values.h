/*
 * rust-values.h: the values of rustc's options by their names.
 *
 * For both command lines that have them: rustc's (rustc-options.h) and clang's,
 * for a Rust source among others (rust-options.h).
 */
#ifndef VCC_COMMAND_RUST_VALUES_H
#define VCC_COMMAND_RUST_VALUES_H

#include <array>

#include "option-table.h"
#include "vroom/options.h"

namespace command
{

inline constexpr std::array rust_editions = {
    ValueName{"2015", vroom::RustEdition::Rust2015},
    ValueName{"2018", vroom::RustEdition::Rust2018},
    ValueName{"2021", vroom::RustEdition::Rust2021},
    ValueName{"2024", vroom::RustEdition::Rust2024}};

inline constexpr std::array rust_crates = {
    ValueName{"bin", vroom::RustCrate::Program},
    ValueName{"lib", vroom::RustCrate::Library},
    ValueName{"proc-macro", vroom::RustCrate::ProceduralMacros}};

inline constexpr std::array rust_panics = {ValueName{"unwind", false},
                                           ValueName{"abort", true}};

inline constexpr std::array rust_debug_formats = {
    ValueName{"full", vroom::RustDebugFormat::Full},
    ValueName{"shallow", vroom::RustDebugFormat::Shallow},
    ValueName{"none", vroom::RustDebugFormat::None}};

inline constexpr std::array rust_broken_pipes = {
    ValueName{"kill", vroom::RustBrokenPipe::Kill},
    ValueName{"error", vroom::RustBrokenPipe::Error},
    ValueName{"inherit", vroom::RustBrokenPipe::Inherit}};

/* rustc's words for a choice of two; the option alone is "on" */
inline constexpr std::array switches = {
    ValueName{"on", true},  ValueName{"off", false}, ValueName{"yes", true},
    ValueName{"no", false}, ValueName{"true", true}, ValueName{"false", false},
    ValueName{"y", true},   ValueName{"n", false},   ValueName{"", true}};

} // namespace command
#endif
