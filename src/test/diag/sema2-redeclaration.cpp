/* diag-vxx-flags: -std=c++20 -fsema2 */
/* the rules of one name declared twice in the global namespace */
int a;
int a;              /* [basic.def.odr]: a second definition */
int g();
int g;              /* [basic.scope.declarative]: a function, then a variable */
int h;
int h();            /* ... a variable, then a function */
int k() { return 0; }
int k() { return 1; } /* [basic.def.odr]: a second function definition */
int main;           /* [basic.start.main] */
