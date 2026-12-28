/*
 * toolchain.cpp: finding the parts that are not ours (vroom/toolchain.h).
 * A stub, but for a request that wants none of them.
 */
#include "vroom/toolchain.h"

namespace vroom
{

Result<Toolchain> toolchain_find(const ToolchainRequest &request,
                                 Files & /*files*/)
{
    Result<Toolchain> result;
    if (!request.standard_includes && !request.startup_files &&
        !request.default_libraries)
        result.status = Status::Ok;
    else
        result.status =
            unimplemented(result.diagnostics, "finding a toolchain");
    return result;
}

Result<ToolchainLinkInputs>
toolchain_link_inputs(const ToolchainRequest &request,
                      const Toolchain & /*toolchain*/, LinkOutput /*output*/)
{
    Result<ToolchainLinkInputs> result;
    if (!request.startup_files && !request.default_libraries)
        result.status = Status::Ok;
    else
        result.status =
            unimplemented(result.diagnostics, "a toolchain's link inputs");
    return result;
}

} // namespace vroom
