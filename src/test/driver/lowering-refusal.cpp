// compiled for arm64 with -fvir-lowering-fails (tests.cmake): the lowering refuses a function with a landing pad
void thrower();
int caught(int a)
{
    try {
        thrower();
    } catch (int e) {
        return e;
    }
    return a;
}
