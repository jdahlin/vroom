//% xfail kind=unwind.h bug=T-own-toolchain
//% flags -fexceptions -D_GNU_SOURCE
/* <unwind.h> and _Unwind_Backtrace: how a program lists its callers. */
#include <unwind.h>

static _Unwind_Reason_Code frame(struct _Unwind_Context *context, void *count)
{
    if (_Unwind_GetIP(context))
        ++*(int *)count;
    return _URC_NO_REASON;
}

__attribute__((noinline)) static int depth(int more)
{
    int count = 0;
    if (more)
        return depth(more - 1) + 0 * more;
    _Unwind_Backtrace(frame, &count);
    return count;
}

int main(void)
{
    return depth(0) >= 2 ? 0 : 1;
}
