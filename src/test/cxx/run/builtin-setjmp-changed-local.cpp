//% skip when=os:emscripten why=WebAssembly has no __builtin_setjmp (clang refuses it)
// [ext:gnu_builtins] A local written between __builtin_setjmp and the
// __builtin_longjmp to it, volatile or not, has its new value after.
static void *buffer[5];

[[gnu::noinline]] static void jump() { __builtin_longjmp(buffer, 1); }

[[gnu::noinline]] static int changed(int x)
{
    int a = 0;
    if (__builtin_setjmp(buffer) == 0) {
        while (true) {
            a = 1;
            jump();
        }
    }
    if (a == 0)
        return 0;
    return x;
}

int main() { return changed(7) == 7 ? 0 : 1; }
