/* the shared object of tls_initial_exec.x86_64.c: its own thread-local variables (static, hidden, exported),
   reached by initial-exec TLS: an offset from the thread pointer in .got (R_X86_64_TPOFF64) */
#define INITIAL_EXEC __attribute__((tls_model("initial-exec")))
INITIAL_EXEC __thread int exported = 5;
INITIAL_EXEC __attribute__((visibility("hidden"))) __thread int hidden = 7;
INITIAL_EXEC static __thread long own = 11;
INITIAL_EXEC static __thread int zero[3];

int bump(int n)
{
    exported += n;
    hidden += 2 * n;
    own += 3 * n;
    zero[2] += n;
    return exported * 1000000 + hidden * 10000 + (int)own * 100 + zero[2];
}
