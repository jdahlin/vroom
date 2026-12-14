/* vtest: ok 0 */
/* _Unwind_RaiseException with no frame that handles the exception: the
 * search phase ends at the end of the stack and runs no cleanup. */
#include <unwind.h>

static int cleanups;

static void cleanup(int *p)
{
    cleanups += *p;
}

static struct _Unwind_Exception exc;

__attribute__((noinline)) static int raise_it(void)
{
    int one __attribute__((cleanup(cleanup))) = 1;
    exc.exception_class = 2;
    return _Unwind_RaiseException(&exc);
}

int main(void)
{
    int code = raise_it();
    if (code != _URC_END_OF_STACK)
        return 1;
    if (cleanups != 1) /* its own cleanup, when the function returned */
        return 2;
    return 0;
}
