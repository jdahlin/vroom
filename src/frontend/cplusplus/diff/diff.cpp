/*
 * diff.cpp: [diff] Compatibility: what changed between editions, so that the
 * front end can ask for a named change instead of comparing years.  The table
 * is language-features.inc.
 */
#include "../cplusplus-internal.h"

namespace cplusplus
{

namespace
{

struct LanguageFeatureDescription {
    const char *name;
    StandardEdition since;
    StandardEdition until; /* never: still in the language */
    const char *reference;
};

constexpr EnumArray<LanguageFeature, LanguageFeatureDescription>
    language_features = {{
#define LANGUAGE_FEATURE(name, text, since, until, reference)                  \
    {text, StandardEdition::since, StandardEdition::until, reference},
#include "frontend/cplusplus/language-features.inc"
#undef LANGUAGE_FEATURE
    }};

} // namespace

/* whether the edition in effect has the feature */
bool ImplementationDefinedBehavior::has(LanguageFeature feature) const
{
    const LanguageFeatureDescription &f = language_features[feature];
    return edition >= f.since && edition < f.until;
}

} // namespace cplusplus

namespace cplusplus
{

namespace
{

struct ExtensionDescription {
    const char *name;
    ExtensionVendor vendor;
    const char *reference;
};

constexpr EnumArray<Extension, ExtensionDescription> extensions = {{
#define EXTENSION(name, text, vendor, reference)                               \
    {text, ExtensionVendor::vendor, reference},
#include "frontend/cplusplus/extensions.inc"
#undef EXTENSION
}};

} // namespace

bool ImplementationDefinedBehavior::has(Extension e) const
{
    auto vendor = static_cast<unsigned>(extensions[e].vendor);
    /* (-fdeclspec: __declspec alone, clang's DeclSpecKeyword) */
    if (e == Extension::MicrosoftDeclspec && declspec_keyword)
        return true;
    if (vendor == static_cast<unsigned>(ExtensionVendor::Microsoft))
        return microsoft_extensions;
    if (e == Extension::ClangBlocks)
        return blocks;
    return extension_vendors >> vendor & 1;
}

} // namespace cplusplus
