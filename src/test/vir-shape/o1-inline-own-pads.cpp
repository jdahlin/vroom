// A function with a cleanup of its own is inlined where the caller has one too (every member of
// std::vector that allocates or destroys): its landing pad catches what the caller's does, and
// goes on to the caller's cleanup by a jump, not by `resume` (vir/inline.cpp, `unwind`).  Kept a
// call, the caller's object had to stay in memory (Shootout-C++/ary).
// ROW: none
// TARGETS: x64 a64
// LEVEL: -O1
// STAGE: redundant-extensions
// FLAGS: -fvir-cxx=only -fexceptions
// CHECK-NOT: _Z6calleri: invoke @_Z6calleei
// CHECK: _Z6calleri: landingpad cleanup catch @_ZTIi
// COUNT: _Z6calleri: resume: 1
void may_throw(int);
void note(int) noexcept;
struct Guard {
    int id;
    ~Guard()
    {
        note(id);
    }
};
inline void callee(int n)
{
    Guard g{1};
    may_throw(n);
}
int caller(int n)
{
    Guard g{2};
    try {
        callee(n);
    } catch (int i) {
        return i;
    }
    return 0;
}
