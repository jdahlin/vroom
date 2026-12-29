/* __attribute__((naked)): assembly alone, which names no parameter */
__attribute__((naked)) int returns(int a) { __asm__("nop"); return a; }
__attribute__((naked)) int operand(int a) { __asm__("nop" :: "r"(a)); }
__attribute__((naked)) int nothing(int a) { __asm__("nop"); ; }
