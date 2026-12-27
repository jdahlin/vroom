int counter = 1;
int add(int a, int b) { return a + b; }
int weak_default(void) { return 9; }
const char *msg(void) { return "hello"; }
const char *msg2(void) { return "hello"; }
int unused_function(int x) { return x * 3; }
long long big = 0x123456789abcdefLL;
int *pcounter = &counter;
int (*padd)(int, int) = add;
