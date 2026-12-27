/* the shared object interposed_imported.x86_64.c is linked against: its calls and its data go through its PLT and GOT.
   What the functions return is read, so that a compiler may not take one for its value in the calls below */
static volatile int one = 1;
__attribute__((noinline)) int replaced(void) { return one; }
__attribute__((noinline)) int replaced_weak(void) { return one; }
__attribute__((noinline)) int kept(void) { return one; }
__attribute__((noinline)) int kept_hidden(void) { return one; }
int counter = 1;
int wide[16];

int library_replaced(void) { return replaced(); }
int library_replaced_weak(void) { return replaced_weak(); }
int library_kept(void) { return kept(); }
int library_kept_hidden(void) { return kept_hidden(); }
int library_counter(void) { return ++counter; }
void library_fill(void)
{
    for (int i = 0; i < 16; i++)
        wide[i] = i;
}
