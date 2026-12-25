// clang's __reference_converts_from_temporary and
// __reference_constructs_from_temporary on a reference to an incomplete
// class: bound directly ([dcl.init.ref]/5.1), no temporary
// (libc++'s unique_ptr<Incomplete>::operator*)
struct Incomplete;
template <class T, class U>
inline const bool converts = __reference_converts_from_temporary(T, U);
template <class T, class U>
inline const bool constructs = __reference_constructs_from_temporary(T, U);
static_assert(!converts<Incomplete &, Incomplete &>, "");
static_assert(!converts<const Incomplete &, Incomplete &>, "");
static_assert(!constructs<const Incomplete &, const Incomplete &>, "");
static_assert(!constructs<Incomplete &&, Incomplete &>, "");
int main() { return 0; }
