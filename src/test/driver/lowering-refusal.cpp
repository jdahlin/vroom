// compiled for arm64 with VCC_TEST_EXCEPTIONS_LOWERING=1 (tests.cmake): the lowering refuses a function with a landing pad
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
