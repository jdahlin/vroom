/* serialize.cpp: a job as bytes, and back (vroom/serialize.h).  A stub. */
#include "vroom/serialize.h"

namespace vroom
{

Status compile_job_write(const CompileJob & /*job*/, common::Buffer & /*bytes*/,
                         Diagnostics &diagnostics)
{
    return unimplemented(diagnostics, "writing a job as bytes");
}

Status compile_job_read(common::VspanRange<const uint8_t> /*bytes*/,
                        Storage & /*storage*/, CompileJob & /*job*/,
                        Diagnostics &diagnostics)
{
    return unimplemented(diagnostics, "reading a job from bytes");
}

} // namespace vroom
