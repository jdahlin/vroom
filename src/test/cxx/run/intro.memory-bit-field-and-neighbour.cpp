//% skip when=os:emscripten why=starts a thread, which a module built without -pthread cannot
/* cxx-run-requires: os!=windows */
/* [intro.memory]/3: a bit-field and the member after it are two memory
   locations, as are two bit-fields that one of width zero separates: a store
   to one rewrites no other, though its declared type's unit holds both */
extern "C" {
typedef unsigned long pthread_t;
int pthread_create(pthread_t *, const void *, void *(*)(void *), void *);
int pthread_join(pthread_t, void **);
}
struct Plain { int field : 8; unsigned char neighbour; };
struct Base { Base() : field(0) {} int field : 8; };
struct Tail : Base { unsigned char neighbour = 0; };
struct Separated { unsigned field : 8; unsigned char : 0; unsigned neighbour : 8; };
struct Observed { volatile int field : 8; unsigned char neighbour; };
constexpr int rounds = 2000000;
template <class T> void *store_field(void *at)
{
    T *object = static_cast<T *>(at);
    for (int i = 0; i < rounds; i++) {
        object->field = i & 63;
        asm volatile("" ::: "memory");
    }
    return nullptr;
}
template <class T> bool independent()
{
    T object{};
    pthread_t other;
    if (pthread_create(&other, nullptr, store_field<T>, &object))
        return false;
    bool kept = true;
    for (int i = 0; i < rounds; i++) {
        object.neighbour = i & 127;
        asm volatile("" ::: "memory");
        kept = kept && object.neighbour == (i & 127);
    }
    return !pthread_join(other, nullptr) && kept;
}
int main()
{
    if (!independent<Plain>())
        return 1;
    if (!independent<Tail>())
        return 2;
    if (!independent<Separated>())
        return 3;
    if (!independent<Observed>())
        return 4;
    return 0;
}
