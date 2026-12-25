/* diag-vxx-flags: -std=c++20 -fsema2 */
/* sema2: [dcl.init.list]/7 narrowing conversions in list-initialization,
   [dcl.init]/14 and [dcl.init.list]/3.12 more than one element for a
   scalar, as clang diagnoses them */
double d = 1.5;
long L = 1;
int k = 1;
int *q;
int a1{d};
char a2{300};
char a3{L};
float a4{d};
float a5{1e300};
int a6{1.0};
float a7{k};
float a8{16777217};
unsigned a9{-1};
bool a10{q};
int a11{1, 2};
int a12(1, 2);
int a13 = {1, 2};
int a14 = {d};
char ok1{100};
float ok2{16777216};
float ok3{1.5};
unsigned ok4{1};
