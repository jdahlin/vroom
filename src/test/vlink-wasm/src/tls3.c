_Thread_local int ta = 3;
const char *s = "str";
int d = 4;
int z[10];
int get(void) { return ta + d + z[1] + s[0]; }
