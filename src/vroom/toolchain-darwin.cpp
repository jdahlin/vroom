/*
 * toolchain-darwin.cpp: a macOS SDK, and what a program links there.
 *
 * All of the system is in the SDK: its headers, libc++, and lists of what its
 * libraries have.  There are no startup files: the system calls main itself.
 */
#include "toolchain-search.h"

namespace vroom
{

/* where Apple's tools install one; the last is the one xcode-select chose */
static constexpr std::array<std::string_view, 4> sdk_places = {
    "/Library/Developer/CommandLineTools/SDKs/MacOSX.sdk",
    "/Applications/Xcode.app/Contents/Developer/Platforms/MacOSX.platform/"
    "Developer/SDKs/MacOSX.sdk",
    "/var/db/xcode_select_link/SDKs/MacOSX.sdk",
    "/var/db/xcode_select_link/Platforms/MacOSX.platform/Developer/SDKs/"
    "MacOSX.sdk"};

/* false: there is none */
static bool sdk_find(const ToolchainRequest &request, Search &search,
                     Toolchain &found)
{
    /* the command's is used whatever is in it, as clang does; "/" is the system
       itself, of a time when that had the headers */
    if (!request.sysroot.empty()) {
        search.note(ToolchainPart::MacosSdk, Verdict::Used, request.sysroot);
        return true;
    }
    std::string_view sdk;
    if (!request.sdk_directory.empty() &&
        search.look(ToolchainPart::MacosSdk,
                    search.join({request.sdk_directory})))
        sdk = search.join({request.sdk_directory});
    for (const std::string_view place : sdk_places)
        if (sdk.empty() && search.look(ToolchainPart::MacosSdk, place))
            sdk = place;
    found.sysroot = sdk;
    return !sdk.empty();
}

void darwin_find(const ToolchainRequest &request, Search &search,
                 Toolchain &found)
{
    if (!sdk_find(request, search, found)) {
        search.compiler_headers(request.resource_directory);
        return;
    }
    search.headers(HeaderOwner::Libcxx, IncludeKind::System,
                   search.below_sysroot({"/usr/include/c++/v1"}));
    search.headers(HeaderOwner::CLibrary, IncludeKind::System,
                   search.below_sysroot({"/usr/local/include"}));
    search.compiler_headers(request.resource_directory);
    search.headers(HeaderOwner::CLibrary, IncludeKind::SystemC,
                   search.below_sysroot({"/usr/include"}));
    for (const std::string_view frameworks :
         {"/System/Library/Frameworks", "/System/Library/SubFrameworks",
          "/Library/Frameworks"})
        search.headers(HeaderOwner::CLibrary, IncludeKind::SystemFramework,
                       search.below_sysroot({frameworks}));
    search.libraries(search.below_sysroot({"/usr/lib"}));
    search.libraries(search.below_sysroot({"/usr/local/lib"}));
    const std::string_view settings =
        search.below_sysroot({"/SDKSettings.json"});
    if (search.exists(settings))
        found.sdk_settings = settings;
}

void darwin_runtime(const LinkOptions &link, RuntimeList &list)
{
    if (!link.runtime.default_libraries)
        return;
    /* (Apple has no static libc++, so asking for one changes nothing) */
    if (link.runtime.is_cxx && link.runtime.cxx_library)
        list.library("c++");
    list.library("System");
}

} // namespace vroom
