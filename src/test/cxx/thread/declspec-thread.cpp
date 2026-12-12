/* cxx-run-vflags: -fms-extensions */
// [ext:microsoft_declspec] __declspec(thread): one object per thread, as
// __thread's, constant-initialized.
extern "C" {
typedef unsigned long pthread_t;
int pthread_create(pthread_t *, const void *, void *(*)(void *), void *);
int pthread_join(pthread_t, void **);
}
int __declspec(thread) counter = 7;
struct Pair {
    int a, b;
};
__declspec(thread) Pair pair = {1, 2};
static int step() {
    pair.a += pair.b;
    return ++counter + pair.a;
}
static void *run(void *out) {
    *static_cast<int *>(out) = step();
    return nullptr;
}
int main() {
    if (step() != 8 + 3 || step() != 9 + 5)
        return 1;
    int other = 0;
    pthread_t t;
    if (pthread_create(&t, nullptr, run, &other) || pthread_join(t, nullptr))
        return 2;
    if (other != 8 + 3)
        return 3;
    if (step() != 10 + 7)
        return 4;
    return 0;
}
