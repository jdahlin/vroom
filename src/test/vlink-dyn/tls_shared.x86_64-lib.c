/* the shared object of tls_shared.x86_64.c: thread-local variables reached by general-dynamic TLS (an exported one
   and a hidden one, symbolic and local DTPMOD64/DTPOFF64 pairs) and by local dynamic */
__thread int counter = 5;
__thread int other;
static __thread long hidden = 7;
__attribute__((tls_model("local-dynamic"))) static __thread int module_local = 11;
__attribute__((tls_model("local-dynamic"))) static __thread int module_local_two = 13;

int bump(int n)
{
    counter += n;
    other += 2;
    hidden += 3;
    module_local += n;
    module_local_two += 2;
    return counter * 1000000 + other * 10000 + (int)hidden * 100 +
           module_local + module_local_two;
}
