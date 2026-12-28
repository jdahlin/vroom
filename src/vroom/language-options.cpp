/*
 * language-options.cpp: the defaults of the languages
 * (language_options_resolve).  They are clang 23's and rustc's.
 */
#include "vroom/options.h"

namespace vroom
{

template <class T> static void fill(std::optional<T> &option, T value)
{
    if (!option)
        option = value;
}

/* `trigraphs`: the standard has them */
static void family_resolve(CFamilyOptions &family, bool trigraphs,
                           const Target &target)
{
    const bool is_windows = target.system == System::Windows;
    const bool is_darwin = target.system == System::Darwin;
    const bool is_microsoft = target.abi == Abi::Microsoft;

    /* (Apple's and Microsoft's A64 differ from the architecture's own ABI) */
    fill(family.signed_char,
         target.architecture != Architecture::A64 || is_darwin || is_windows);
    fill(family.short_wchar, is_windows);
    fill(family.microsoft_compatibility, is_microsoft);
    fill(family.trigraphs, trigraphs && !*family.microsoft_compatibility);
    fill(family.microsoft_extensions, *family.microsoft_compatibility);
    fill(family.microsoft_bitfields, is_windows);
    fill(family.declspec, *family.microsoft_extensions);
    fill(family.blocks, is_darwin);
}

LanguageOptions language_options_resolve(const LanguageOptions &language,
                                         const CodegenRequest &codegen,
                                         const Target &target)
{
    LanguageOptions resolved = language;
    if (auto *c = std::get_if<COptions>(&resolved)) {
        family_resolve(c->family,
                       !c->gnu_extensions && c->standard < CStandard::C23,
                       target);
        fill(c->gnu_inline, c->standard < CStandard::C99);
        fill(c->anonymous_tagged_records, *c->family.microsoft_extensions);
    } else if (auto *cxx = std::get_if<CxxOptions>(&resolved)) {
        family_resolve(
            cxx->family,
            !cxx->gnu_extensions && cxx->standard < CxxStandard::Cxx17, target);
        fill(cxx->char8_type, cxx->standard >= CxxStandard::Cxx20);
        fill(cxx->aligned_new, cxx->standard >= CxxStandard::Cxx17);
    } else if (auto *rust = std::get_if<RustOptions>(&resolved)) {
        const bool is_debug = codegen.settings.level == OptimizationLevel::O0;
        fill(rust->debug_assertions, is_debug);
        fill(rust->overflow_checks, *rust->debug_assertions);
        fill(rust->unsafe_checks, *rust->debug_assertions);
    }
    return resolved;
}

} // namespace vroom
