/* sema2: what GNU's attributes ask of a function's calls and code
 * ([ext:gnu_attributes]): noinline, noipa and optnone are not inlined;
 * not_tail_called, disable_tail_calls, optnone and returns_twice make no
 * call a jump; no_stack_protector has no canary; retain is a section
 * --gc-sections keeps.
 *
 * Why: sema2 took all of them as hints and dropped them (found by the audit
 * of its attribute table).
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O2
 * FLAGS: -std=c++20 -fsema2 -fstack-protector-strong
 * MATCH: _Z13calls_inlinedv: movl\t\$1
 * MATCH: _Z14calls_noinlinev: (call|jmp).*_Z10not_inlinev
 * MATCH: _Z11calls_noipav: (call|jmp).*_Z7not_ipav
 * MATCH: _Z13calls_optnonev: (call|jmp).*_Z13not_optimizedv
 * MATCH: _Z14calls_templatev: (call|jmp).*_Z9template1IiEiv
 * MATCH: _Z9tail_callv: jmp.*_Z8externalv
 * MATCH: _Z10not_a_tailv: call.*_Z14never_a_targetv
 * MATCH: _Z8no_tailsv: call.*_Z8externalv
 * MATCH: _Z14optnone_callerv: call.*_Z8externalv
 * MATCH: _Z13returns_againv: call.*_Z5againv
 * MATCH: _Z7guardedv: %fs:40
 * NO-MATCH: _Z11not_guardedv: %fs:40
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
