//% skip when=os:darwin why=its assembler names lack Mach-O's underscore
/* [ext:gnu_attributes], [impl.clang] #pragma GCC visibility, #pragma weak and
   #pragma redefine_extname: the symbols' visibility, binding and names */
extern "C" int printf(const char *, ...);

void declared_visible();
#pragma GCC visibility push(hidden)
int hidden_variable = 1;
void hidden_function() {}
void declared_hidden();
class HiddenClass {
public:
    virtual ~HiddenClass();
    void member();
    static int data;
};
HiddenClass::~HiddenClass() {}
int HiddenClass::data = 2;
template <class T> int hidden_template(T value) { return value; }
template <class T> T hidden_variable_template = T(3);
template <class T> struct HiddenFamily {
    int member();
};
template <class T> int HiddenFamily<T>::member() { return sizeof(T); }
enum class HiddenEnum { one };
__attribute__((visibility("default"))) void visible_by_attribute() {}
struct __attribute__((type_visibility("default"))) VisibleType {
    virtual ~VisibleType();
};
VisibleType::~VisibleType() {}
namespace inner
{
void in_namespace() {}
} // namespace inner
#pragma GCC visibility push(default)
void visible_function() {}
#pragma GCC visibility pop
void hidden_again() {}
#pragma GCC visibility push(protected)
void protected_function() {}
#pragma GCC visibility pop
#pragma GCC visibility pop
void declared_visible() {}
void declared_hidden() {}
void HiddenClass::member() {}
template <class T> int visible_template() { return 4; }

/* before the declaration, after it, and of a name declared in C++ too */
#pragma weak weak_before
extern "C" int weak_before() { return 5; }
extern "C" int weak_between();
#pragma weak weak_between
extern "C" int weak_between() { return 6; }
extern "C" int weak_never_defined();
#pragma weak weak_never_defined
namespace inner
{
int weak_before() { return 7; }
} // namespace inner

#pragma redefine_extname renamed_before new_before
extern "C" int renamed_before() { return 8; }
extern "C" int renamed_after();
#pragma redefine_extname renamed_after new_after
extern "C" int renamed_after() { return 9; }
extern "C" int renamed_variable;
#pragma redefine_extname renamed_variable new_variable
int renamed_variable = 10;
extern "C" int new_before();
extern "C" int called_new() { return new_before(); }

int main()
{
    HiddenClass object;
    VisibleType visible;
    object.member();
    int sum = hidden_template(1) + hidden_variable_template<int> +
              HiddenFamily<int>().member() + visible_template<int>() +
              visible_template<HiddenClass>() + visible_template<HiddenEnum>();
    printf("%d %d %d %d %d %d\n", sum, weak_before(), weak_between(),
           inner::weak_before(), renamed_before(), renamed_after());
    printf("%d %d\n", renamed_variable, called_new());
    printf("%s\n", weak_never_defined ? "defined" : "undefined");
    return 0;
}
