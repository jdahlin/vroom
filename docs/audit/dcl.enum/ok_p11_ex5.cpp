struct X { enum direction { left='l', right='r' };
  int f(int i) { return i==left ? 0 : i==right ? 1 : 2; } };
void g(X* p) { int i; i = p->f(X::right); i = p->f(p->left); X x; i = x.right; }
