// ROW: simplify
// LEVEL: -O1
// STAGE: simplify
// COUNT: narrow: load.*: 0
// COUNT: other: load.*: 0
/* A byte stored to a global is what a later load of it reads, past a store to another global
   (also an indexed one).  Why: Dhrystone's Char1Glob = 'A' and later reads of it. */
char c1;
int g[100], h;
int narrow(int n) { c1 = 65; h = n; return c1 + h; }
int other(int n) { c1 = 65; g[n] = 3; return c1; }
