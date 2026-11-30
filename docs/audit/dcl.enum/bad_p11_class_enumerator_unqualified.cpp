struct X { enum d { left }; int f(int); }; void g(X* p) { p->f(left); }
