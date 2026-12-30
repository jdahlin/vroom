/* diag-flags: -std=c23 -ferror-limit=0 */
/* C23 6.4.4: numbers and characters that are no constants, in the words of
   lex::read_number and lex::read_character (cxx-literals-invalid.cpp: C++) */
int n0 = sizeof(1.0lf);
int n1 = sizeof(1.0fF);
int n2 = sizeof(1.0bf16);
int n3 = sizeof(0x1.0);
int n4 = sizeof(0x.);
int n5 = sizeof(1e);
int n6 = sizeof(0x);
int n7 = sizeof(0b);
int n8 = sizeof(0b2);
int n9 = sizeof(09);
int n10 = sizeof(1ulu);
int n11 = sizeof(1lul);
int n12 = sizeof(1lL);
int n13 = sizeof(1u8);
int n14 = sizeof('\x');
int n15 = sizeof('\x{}');
int n16 = sizeof('\x{41');
int n17 = sizeof('\x{4g}');
int n18 = sizeof('\o');
int n19 = sizeof('\N');
int n20 = sizeof('\N{nope}');
int n21 = sizeof('\N{A');
int n22 = sizeof('\777');
int n23 = sizeof('\u12');
int n24 = sizeof('\u');
int n25 = sizeof('\ud800');
int n26 = sizeof('\x100');
int n27 = sizeof(u'\U0001F600');
int m0 = sizeof(18446744073709551615);
const char s0[] = "\400\q";
