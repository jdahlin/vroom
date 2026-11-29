// [ext:gnu_attributes] assume_aligned and tls_model change what code may
// be generated, not what it does (V8's cppgc and g_current_isolate_)
constexpr int alignment = 8;
alignas(16) static long storage[4];

__attribute__((assume_aligned(2 * alignment))) static long *block()
{
    return storage;
}

__attribute__((tls_model("local-exec"))) static thread_local int current = 5;

struct Isolate {
    int id;
};
Isolate isolate{7};
__attribute__((tls_model("initial-exec"))) extern __thread Isolate *now;
__thread Isolate *now = &isolate;

int main()
{
    block()[1] = 3;
    current++;
    if (storage[1] != 3 || current != 6 || now->id != 7)
        return 1;
    return 0;
}
