// [dcl.stc]: register until C++17 ([diff.cpp14.dcl.dcl]/1), one declaration
// per rule: vtest sema compares each verdict with clang's.
void block(register int a) { register int b = a; (void)b; } /*% error */
void with_static() { static register int x; }   // error: two storage classes /*% error */
void with_extern() { extern register int y; }   // error /*% error */
void with_typedef() { typedef register int I; } // error /*% error */
register int at_namespace;                      // error /*% error */
register void function();                        // error /*% error */
struct S { register int member; };              // error /*% error */
void local_function() { register void g(); }    // error /*% error */
