/* [expr.typeid]/2: typeid of a glvalue of polymorphic class type refers to
   the dynamic type: analysed, not lowered. */
/* cxx-unsupported: lowering */
namespace std {
class type_info {
public:
    const char *name_;
};
} // namespace std
struct V {
    virtual ~V();
};
const std::type_info &f(V &v) { return typeid(v); }
