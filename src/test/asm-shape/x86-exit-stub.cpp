/* A local static variable has no guard's calls with -fno-threadsafe-statics,
 * and its destructor is registered by a stub with atexit with
 * -fno-use-cxa-atexit, as clang.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O2
 * FLAGS: -std=c++20 -fno-threadsafe-statics -fno-use-cxa-atexit
 * TEXT: _Z4madev: leaq\t__dtor__ZZ4madevE6object\(%rip\), %rdi\n\tcallq\tatexit
 * COUNT: _Z4madev: __cxa_: 0
 */
struct Object {
    Object();
    ~Object();
};
Object &made()
{
    static Object object;
    return object;
}
