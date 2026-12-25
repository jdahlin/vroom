struct snake_case { int a; };
class CamelOk final : public Base<int> { };
enum class Mode : unsigned char { Fast, slow_one = 3, FOO, A64, Bar[2], X(1) };
enum Plain { one, Two };
union my_union {};
using bad_alias = int;
using GoodAlias = int;
using namespace std;
struct [[nodiscard]] attr_one { };
struct Fwd;
struct Q final : B::C { };
enum class Final final { };
// struct commented_out { };
const char *s = "struct in_string {";
#define M struct macro_struct {
struct Outer { struct inner_name { }; };
struct value_type { };
struct unordered_map {};
