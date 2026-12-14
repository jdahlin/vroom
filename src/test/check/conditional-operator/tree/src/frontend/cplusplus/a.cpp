// a ? b : c in a comment is fine
int f(int a) { return a ? 1 : 2; }
const char *s = "what?";
char q = '?';
/* block
   a ? b */
int g(int a) { return a ?: 3; }
