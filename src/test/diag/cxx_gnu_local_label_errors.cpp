void a(){ ; __label__ L; L:; }
void b(){ __label__ L, L; L:; }
void c(){ __label__ L; }
void d(){ __label__ L; goto L; L:; }
