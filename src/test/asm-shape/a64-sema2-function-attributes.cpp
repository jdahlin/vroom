/* sema2: what GNU's attributes ask of a function's calls and code
 * ([ext:gnu_attributes]): noinline, noipa and optnone are not inlined;
 * not_tail_called, disable_tail_calls, optnone and returns_twice make no
 * call a jump; no_stack_protector has no canary; retain is a section
 * --gc-sections keeps.
 *
 * Why: sema2 took all of them as hints and dropped them (found by the audit
 * of its attribute table).
 *
 * TARGET: aarch64-linux-gnu
 * LEVEL: -O2
 * FLAGS: -std=c++20 -fsema2 -fstack-protector-strong
 * MATCH: _Z13calls_inlinedv: mov\tx0, #0x1
 * MATCH: _Z14calls_noinlinev: (bl|b)\t.*_Z10not_inlinev
 * MATCH: _Z11calls_noipav: (bl|b)\t.*_Z7not_ipav
 * MATCH: _Z13calls_optnonev: (bl|b)\t.*_Z13not_optimizedv
 * MATCH: _Z14calls_templatev: (bl|b)\t.*_Z9template1IiEiv
 * MATCH: _Z9tail_callv: \tb\t.*_Z8externalv
 * MATCH: _Z10not_a_tailv: bl\t.*_Z14never_a_targetv
 * MATCH: _Z8no_tailsv: bl\t.*_Z8externalv
 * MATCH: _Z14optnone_callerv: bl\t.*_Z8externalv
 * MATCH: _Z13returns_againv: bl\t.*_Z5againv
 * MATCH: _Z7guardedv: __stack_chk_guard
 * NO-MATCH: _Z11not_guardedv: __stack_chk_guard
 */
int inlined() { return 1; }
__attribute__((noinline)) int not_inline() { return 1; }
__attribute__((noipa)) int not_ipa() { return 1; }
[[clang::optnone]] int not_optimized() { return 1; }
template <class T> [[gnu::noinline]] int template1() { return 1; }

int calls_inlined() { return inlined(); }
int calls_noinline() { return not_inline(); }
int calls_noipa() { return not_ipa(); }
int calls_optnone() { return not_optimized(); }
int calls_template() { return template1<int>(); }

int external();
__attribute__((not_tail_called)) int never_a_target();
__attribute__((returns_twice)) int again();
int tail_call() { return external(); }
int not_a_tail() { return never_a_target(); }
__attribute__((disable_tail_calls)) int no_tails() { return external(); }
__attribute__((optnone)) int optnone_caller() { return external(); }
int returns_again() { return again(); }

void fill(char *);
void guarded()
{
    char buffer[32];
    fill(buffer);
}
__attribute__((no_stack_protector)) void not_guarded()
{
    char buffer[32];
    fill(buffer);
}
