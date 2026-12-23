/* cxx-run-units: basic.link-weak-definition-replaced-2.cpp basic.link-weak-definition-replaced-3.c */
/* [ext:gnu_attributes] weak: another unit's definition, which is not weak,
   replaces the weak one here, whichever the linker reads first; the weak one
   is used where there is no other.  (On COFF a weak definition is a weak
   external; as a COMDAT it clashed with the other definition.) */
extern "C" {
__attribute__((weak)) int replaced(int a) { return a + 1; }
__attribute__((weak)) int replaced_object = 1;
__attribute__((weak)) int kept(int a) { return a + 2; }
__attribute__((weak)) int kept_object = 2;
int strong_first(int a) { return a + 20; }
int from_c(int a);
int (*through)(int) = replaced;
}
int calls_strong_first(int a);

int main()
{
    if (replaced(0) != 10 || through(1) != 11 || replaced_object != 100)
        return 1;
    if (kept(0) != 2 || kept_object != 2)
        return 2;
    if (calls_strong_first(0) != 20 || from_c(0) != 30)
        return 3;
    return 0;
}
