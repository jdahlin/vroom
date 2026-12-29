/* [ext:gnu_attributes] naked: assembly alone */
__attribute__((naked)) int returns(int a) { asm("nop"); return a; }
template <typename T> [[gnu::naked]] void local() { T t; asm("nop"); }
template void local<int>();
[[gnu::naked]] void nothing() { asm("nop"); ; }
