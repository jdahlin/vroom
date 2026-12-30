int common_one; int f(void){return 1;} __attribute__((weak)) int w(void){return 2;} static int s; extern int u; int g(void){return u+s;}
