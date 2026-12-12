void a(...) {}
int b(int, ...) { return 0; }
void c(int *, int *, ...) {}
// MSVC: ?a@@YAXZZ
// MSVC: ?b@@YAHHZZ
// MSVC: ?c@@YAXPEAH0ZZ
