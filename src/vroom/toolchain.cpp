/*
 * toolchain.cpp: finding the parts that are not ours (vroom/toolchain.h).
 * A stub, but for a request that wants none of them.
 */
#include "vroom/invocation.h"
#include "vroom/toolchain.h"

namespace vroom
{

Status toolchain_find(const ToolchainRequest &request,
                      Toolchain & /*toolchain*/, Diagnostics &diagnostics)
{
    if (!request.standard_includes && !request.startup_files &&
        !request.default_libraries)
        return Status::Ok;
    return unimplemented(diagnostics, "finding a toolchain");
}

Status toolchain_link_inputs(const ToolchainRequest &request,
                             const Toolchain & /*toolchain*/,
                             LinkOutput /*output*/,
                             ToolchainLinkInputs & /*inputs*/,
                             Diagnostics &diagnostics)
{
    if (!request.startup_files && !request.default_libraries)
        return Status::Ok;
    return unimplemented(diagnostics, "a toolchain's link inputs");
}

} // namespace vroom
