// Initializers and constant expressions S1b finds ill-formed, one per line,
// and their near misses that are well-formed: vtest sema compares
// each verdict with clang's.
int counter;
const int one = 1;
int narrowed{3.5}; /*% error */
int not_narrowed{3.0 == 3};
char narrowed_char{300}; /*% error */
char fits_char{100};
unsigned narrowed_unsigned{-1}; /*% error */
float narrowed_float{1.0};
float exact_float{1.0f};
long double long_double_from_int{1};
long double long_double_from_big{0x7fffffffffffffffll};
int too_many(1, 2); /*% error */
int scalar_list{1, 2}; /*% error */
int excess[2] = {1, 2, 3}; /*% error */
char short_text[3] = "four"; /*% error */
char from_wide[] = L"wide"; /*% error */
int from_int_array[] = "text"; /*% error */
int not_array[3] = 5; /*% error */
int &unbound_ref = 3; /*% error */
const int &const_ref = 3;
int &&rvalue_from_lvalue = counter; /*% error */
volatile const int &volatile_ref = 3; /*% error */
constexpr int not_constant = counter; /*% error */
constexpr int constant_ = one + 2;
constexpr int uninitialized; /*% error */
int negative[-1]; /*% error */
int negative_expression[one - 2]; /*% error */
int float_bound[2.5]; /*% error */
int *pointer_from_int = 1; /*% error */
int *pointer_from_zero = one - 1; /*% error */
void *pointer_from_double = 0.0; /*% error */
int from_pointer = &counter; /*% error */
const char *string_ = "text";
char *mutable_string = "text";
bool from_null{nullptr};
int shift_too_far = 1 << 40;
int sum = &counter + &counter; /*% error */
int not_lvalue = ++one; /*% error */
int decremented_bool = --counter;
int empty_array[] = {};
