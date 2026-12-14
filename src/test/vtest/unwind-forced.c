/* vtest: ok 0 */
/* _Unwind_ForcedUnwind runs the cleanup attribute of every C frame (through
 * __gcc_personality_v0 and _Unwind_Resume), then the stop function sees the
 * end of the stack. */
#include <stdlib.h>
#include <unwind.h>

static int cleanups, order[4], frames;

static void cleanup(int *id)
{
    order[cleanups++] = *id;
}

static _Unwind_Reason_Code stop(int version, _Unwind_Action actions,
                                _Unwind_Exception_Class class_,
                                struct _Unwind_Exception *e,
                                struct _Unwind_Context *c, void *argument)
{
    (void)version;
    (void)class_;
    (void)e;
    (void)c;
    frames++;
    if (actions & _UA_END_OF_STACK) {
        if (argument == (void *)5 && cleanups == 3 && order[0] == 1 &&
            order[1] == 2 && order[2] == 3 && frames > 3)
            exit(0);
        exit(1);
    }
    return _URC_NO_REASON;
}

static struct _Unwind_Exception exc;

__attribute__((noinline)) static void inner(void)
{
    int id __attribute__((cleanup(cleanup))) = 1;
    exc.exception_class = 1;
    _Unwind_ForcedUnwind(&exc, stop, (void *)5);
}

__attribute__((noinline)) static void middle(void)
{
    int id __attribute__((cleanup(cleanup))) = 2;
    inner();
}

__attribute__((noinline)) static void outer(void)
{
    int id __attribute__((cleanup(cleanup))) = 3;
    middle();
}

int main(void)
{
    outer();
    return 2;
}
