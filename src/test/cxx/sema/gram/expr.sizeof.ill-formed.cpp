// [expr.sizeof], [expr.alignof] and [temp.variadic]'s sizeof...: operands
// that make the program ill-formed, one per line, and their near misses that
// are well-formed (clang's extensions among them: sizeof of void and of a
// function type); vtest sema compares each verdict with clang's.
struct Incomplete;
template <class T> struct Declared;
template <class T> struct Defined { T t; };
struct Bits { int b : 3; int c; };
extern int unknown[];
enum class Opaque : short;
void func();
unsigned long incomplete_class = sizeof(Incomplete); /*% error */
unsigned long incomplete_array_of = sizeof(Incomplete[2]); /*% error */
unsigned long incomplete_template = sizeof(Declared<int>); /*% error */
unsigned long incomplete_array_type = sizeof(int[]); /*% error */
unsigned long incomplete_array_object = sizeof(unknown); /*% error */
unsigned long incomplete_alignof = alignof(Incomplete); /*% error */
unsigned long incomplete_alignof_array = alignof(Incomplete[2]); /*% error */
unsigned long bit_field = sizeof(Bits::b); /*% error */
unsigned long bit_field_object = sizeof(((Bits *)0)->b); /*% error */
unsigned long not_a_pack = sizeof...(bit_field); /*% error */
unsigned long pointer_to_incomplete = sizeof(Incomplete *) + alignof(Incomplete *);
unsigned long reference_to_incomplete = sizeof(Incomplete &); /*% error */
unsigned long rvalue_reference_to_incomplete = sizeof(Incomplete &&); /*% error */
unsigned long reference_to_incomplete_alignof = alignof(Incomplete &); /*% error */
unsigned long pointer_to_member_of_incomplete = sizeof(int Incomplete::*);
unsigned long complete_template = sizeof(Defined<int>);
unsigned long opaque_enum = sizeof(Opaque) + alignof(Opaque);
unsigned long complete_member = sizeof(Bits::c) + sizeof(Bits);
unsigned long void_type = sizeof(void); /*% error */
unsigned long void_alignof = alignof(void); /*% error */
unsigned long void_expression_alignof = alignof((void)0); /*% error */
unsigned long function_type = sizeof(void()); /*% error */
unsigned long function_alignof = alignof(int(int)); /*% error */
unsigned long function_expression = sizeof(func); /*% error */
unsigned long function_pointer = sizeof(&func) + alignof(void (*)());
unsigned long incomplete_array_alignof = alignof(int[]);
unsigned long expression_alignof = alignof(bit_field);
unsigned long expression_gnu_alignof = __alignof__(complete_member);
unsigned long type_of_pointer = sizeof(&unknown) + sizeof(*unknown);
unsigned long incomplete_through_decltype = sizeof(decltype(unknown)); /*% error */
unsigned long incomplete_through_typeof = sizeof(__typeof__(unknown)); /*% error */
unsigned long incomplete_new_array = sizeof(new Incomplete); /*% error */
unsigned long negative_array_bound = sizeof(int[-1]); /*% error */
unsigned long no_operand = sizeof(); /*% may error */
unsigned long type_with_declarator_name = sizeof(int x); /*% may error */
unsigned long unevaluated_call_of_incomplete = sizeof(*(Incomplete *)0); /*% error */
unsigned long void_expression = sizeof((void)0); /*% error */
struct This_in_default_argument { int m; void f(unsigned long = sizeof(this->m)); }; /*% error */
struct Member_in_unevaluated_default_argument { int m; void f(unsigned long = sizeof(m) + alignof(decltype(m))); };
