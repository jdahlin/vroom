extern "C" {
int replaced(int a) { return a + 10; }
int replaced_object = 100;
__attribute__((weak)) int strong_first(int a) { return a + 1; }
int replaced_in_c(int a) { return a + 30; }
}
int calls_strong_first(int a) { return strong_first(a); }
