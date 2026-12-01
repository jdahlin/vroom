// the templates of temp.inst.class-ill-formed.cpp: clang reports a failed
// instantiation inside the template, which is itself well-formed
template <class T> struct holds_reference {
  T &member;
};
template <class T> struct has_array {
  T elements[4];
};
