// [dcl.constinit]/1: constinit on the initializing declaration, a static data
// member defined outside its class (also of a class template, [temp.inst])
template <class T> struct G { static T instance; };
template <class T> constinit T G<T>::instance = {};
struct H { static int v; };
constinit int H::v = 3;
int main() {
  if (G<int>::instance == 0 && H::v == 3)
    return 0;
  return 1;
}
