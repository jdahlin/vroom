// [temp.explicit]/2, [temp.expl.spec]/2: thread_local on explicit
// instantiations and specializations of variables.
template<class T>thread_local T v=T(3); template<>thread_local int v<char> =5; template<>thread_local long v<long> =7;
template<class T>struct S{static thread_local T m;}; template<class T>thread_local T S<T>::m=T(4); template<>thread_local int S<int>::m=6;
template<class T>struct R{static thread_local T m;}; template<class T>thread_local T R<T>::m=T(4); template thread_local int R<int>::m;
int main(){return v<char>+v<long>+S<int>::m+R<int>::m-22;}
