/* [basic.scope.hiding]/2: a class declared after an enumerator of its name
   in the same class scope is hidden by it, and named by an elaborated
   type specifier (LLVM's TargetFrameLowering::DwarfFrameBase). */
#include <stdio.h>

struct Base {
    enum Kind { Register, WasmFrameBase } kind;
    struct WasmFrameBase {
        unsigned index;
    };
    union {
        unsigned reg;
        struct WasmFrameBase wasm;
    } location;
};

int main()
{
    Base b;
    b.kind = Base::WasmFrameBase;
    b.location.wasm.index = 7;
    struct Base::WasmFrameBase w = b.location.wasm;
    printf("%d %u %zu\n", static_cast<int>(b.kind), w.index,
           sizeof(struct Base::WasmFrameBase));
    return 0;
}
