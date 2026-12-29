/* debug-saved.h: the source places of a call inlined on VIR (debug-saved.cpp) */
#ifndef CODEGEN_VIR_DEBUG_SAVED_H
#define CODEGEN_VIR_DEBUG_SAVED_H
#include "../codegen-internal.h"
#include "vir/inline.h"
namespace codegen
{

class DebugCopy final : public vir::CopyLocations
{
  public:
    explicit DebugCopy(CodegenContext *context) : e(context)
    {
    }
    void begin(uint32_t symbol, uint32_t call_location) override;
    uint32_t location(uint32_t of_callee) override;

  private:
    CodegenContext *e;
    const uint32_t *saved = nullptr; /* PrebuiltFunctions::debug_state */
    uint32_t function = 0;
    uint32_t call = 0; /* the call's location */
    uint32_t node = 0; /* the copy's in e->debug_inlines, from 1 */
    bool is_described = false;
};

} // namespace codegen
#endif
