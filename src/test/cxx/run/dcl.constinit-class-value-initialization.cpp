// [dcl.constinit]/2: constinit on a class with a defaulted constructor and
// default member initializers, initialized by {}: constant initialization
struct M {
  M() = default;
  int a = 0;
  int arr[3] = {1, 2, 3};
};
constinit M g1 = {};
template <class T> struct G { static T instance; };
template <class T> constinit T G<T>::instance = {};
int main() {
  if (g1.arr[1] == 2 && G<M>::instance.arr[2] == 3)
    return 0;
  return 1;
}
