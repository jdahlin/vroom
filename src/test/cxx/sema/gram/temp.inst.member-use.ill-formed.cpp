// [temp.inst]/1, [class.access]/4: an error in a function template's
// instantiation (here the access check of a copy in a body, made in the
// template's own context, not its user's) makes the declaration that
// uses it ill-formed, a class whose member function does included
// (clang reports the error in the template, the use in a note).
template <class T> constexpr auto decay_copy(T &&v) { return static_cast<T &&>(v); } /*% error */
template <class T> int member_of(T v) { return v.nope; } /*% error */
struct Pr {
  Pr();
  void use() { decay_copy(*this); } /*% error */
protected:
  Pr(const Pr &);
};
struct Plain { int x; };
struct Uses {
  void use() { member_of(Plain{}); } /*% error */
};
// well-formed: the copy is public
struct Pub {
  Pub();
  void use() { decay_copy(*this); }
};
