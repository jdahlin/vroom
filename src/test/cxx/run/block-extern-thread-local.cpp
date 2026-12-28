//% skip when=os:emscripten why=starts a thread, which a module built without -pthread cannot
/* cxx-run-requires: os!=windows */
// std: c++20
/* [basic.link]/6: a block's extern declaration names the thread_local
   variable of the namespace, declared before it or after, in a template too;
   one that code initializes is initialized before it is read */
extern "C" int printf(const char *, ...);
extern "C" int pthread_create(unsigned long *, const void *, void *(*)(void *),
                              void *);
extern "C" int pthread_join(unsigned long, void **);

extern thread_local int before;
int constant()
{
    extern thread_local int before;
    extern thread_local int after;
    extern __thread int gnu;
    return ++before + 100 * ++after + 10000 * ++gnu;
}
template <class T> T dynamic()
{
    extern thread_local int made;
    return ++made;
}
int next();
thread_local int before = 10;
thread_local int after = 20;
__thread int gnu = 30;
thread_local int made = next();

int next()
{
    return 40;
}
void *thread(void *)
{
    printf("%d %d\n", constant(), dynamic<int>());
    return nullptr;
}
int main()
{
    thread(nullptr);
    unsigned long other;
    pthread_create(&other, nullptr, thread, nullptr);
    pthread_join(other, nullptr);
    thread(nullptr);
}
