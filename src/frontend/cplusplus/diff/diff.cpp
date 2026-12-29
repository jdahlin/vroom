/*
 * diff.cpp: [diff] Compatibility: what changed between editions, so that the
 * front end can ask for a named change instead of comparing years.  The table
 * is language-features.h.
 */
module;

#include <utility>

module cplusplus;

import :internal;

extern "C++" {

namespace cplusplus
{

/* whether the edition in effect has the feature */
bool ImplementationDefinedBehavior::has(LanguageFeature feature) const
{
    const LanguageFeatureDescription &f =
        language_features[std::to_underlying(feature)];
    return edition >= f.since && edition < f.until;
}

} // namespace cplusplus

namespace cplusplus
{

bool ImplementationDefinedBehavior::has(Extension e) const
{
    auto vendor = static_cast<unsigned>(
        extension_descriptions[std::to_underlying(e)].vendor);
    /* (-fdeclspec: __declspec alone, clang's DeclSpecKeyword) */
    if (e == Extension::MicrosoftDeclspec && declspec_keyword)
        return true;
    if (vendor == static_cast<unsigned>(ExtensionVendor::Microsoft))
        return microsoft_extensions;
    if (e == Extension::ClangBlocks)
        return blocks;
    if (e == Extension::ClangObjectiveC)
        return objective_c;
    return extension_vendors >> vendor & 1;
}

} // namespace cplusplus

} // extern "C++"
