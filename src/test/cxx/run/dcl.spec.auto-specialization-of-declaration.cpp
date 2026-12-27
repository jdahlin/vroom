/* [dcl.spec.auto]/13: a specialization of a function template that is only declared, defined in its namespace's enclosing scope */
namespace Qt { template <class T> constexpr auto create(); struct tag{}; } template <> constexpr inline auto Qt::create<Qt::tag>() { return 3; } static constexpr auto d = Qt::create<Qt::tag>(); int main() { return d-3;}
