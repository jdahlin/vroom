// [basic.stc.thread]: thread_local variables across compilers: an initialization
// function _ZTH where the definition needs code, none where it does not
extern int made;
struct Counted {
    int v;
    Counted();
};
extern thread_local Counted callee_object;
extern thread_local int callee_dynamic;
extern thread_local int callee_plain;
extern thread_local Counted &callee_reference;
namespace ns {
extern thread_local int n;
}
struct Holder {
    static thread_local Counted member;
};
inline thread_local Counted shared_inline;
extern thread_local int caller_dynamic;
int callee_check();
