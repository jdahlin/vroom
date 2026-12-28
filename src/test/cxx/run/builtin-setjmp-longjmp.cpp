//% skip when=os:emscripten why=WebAssembly has no __builtin_longjmp (clang refuses it)
/* [ext:gnu_library_builtins] __builtin_setjmp returns twice; __builtin_longjmp leaves nested calls */
extern "C" int printf(const char*,...);
void *buf[5];
__attribute__((noinline)) void jump(int n){ if(n==0) __builtin_longjmp(buf,1); jump(n-1); }
int main(){
  volatile int count = 0;
  if (__builtin_setjmp(buf) == 0) { count = 5; jump(3); printf("not here\n"); }
  else printf("back %d\n", (int)count);
  return 0;
}
