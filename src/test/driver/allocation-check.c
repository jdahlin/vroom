/* compiled with -fvir-check-fails (tests.cmake): every allocation is refused */
int scaled(int a)
{
    return a * 3;
}
