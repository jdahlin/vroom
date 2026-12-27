__attribute__((weak)) int replaced_in_c(int a) { return a + 3; }
int from_c(int a) { return replaced_in_c(a); }
