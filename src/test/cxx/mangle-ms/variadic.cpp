void a(...) {}
int b(int, ...) { return 0; }
void c(int *, int *, ...) {}
// MANGLE: ?a@@YAXZZ
// MANGLE: ?b@@YAHHZZ
// MANGLE: ?c@@YAXPEAH0ZZ
