__attribute__((visibility("hidden"))) int f_default(void);
int uses_hidden(void) { return f_default(); }
