/* sema2: tls_model("...") of a thread_local variable is the access asked
 * for where it is stronger than the output's, general dynamic under -fPIC
 * ([ext:gnu_attributes], [basic.stc.thread]).
 *
 * Why: sema2 took it as a hint and called __tls_get_addr.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O2
 * FLAGS: -std=c++20 -fsema2 -fPIC
 * MATCH: _Z7of_unitv: __tls_get_addr
 * NO-MATCH: _Z10of_programv: __tls_get_addr
 * MATCH: _Z10of_programv: @GOTTPOFF
 * MATCH: _Z13of_executablev: @TPOFF
 */
static thread_local int general = 5;
__attribute__((tls_model("initial-exec"))) static thread_local int initial = 5;
[[gnu::tls_model("local-exec")]] static thread_local int local = 5;
int of_unit() { return general++; }
int of_program() { return initial++; }
int of_executable() { return local++; }
