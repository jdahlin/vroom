// new T[]{...}: the bound is the number of elements (C++14, an extension before)
/* cxx-run-flags: -std=c++14 */
int *f(){ return new int[]{1,2,3}; }
char *g(){ return new char[]{'a','b'}; }
int main(){ int*p=f(); char*q=g(); int r = p[0]+p[1]+p[2]-6 + (q[0]=='a'?0:1) + (q[1]=='b'?0:1); delete[] p; delete[] q; return r; }
