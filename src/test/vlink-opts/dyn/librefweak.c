__attribute__((weak)) int from_archive(void);
int may_use_archive(void) { return from_archive && from_archive(); }
