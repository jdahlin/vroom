/* cxx-run-flags: -std=c++20 -fsema2 */
/* [dcl.type.auto.deduct]/4, [temp.dep.type]/1: the std::initializer_list deduced
   from objects of the class template itself, its nested class or enumeration, a
   function template's local class or this is dependent: it is made at
   instantiation, for a variable and for the range of a for statement */
namespace std
{
template <class E> class initializer_list
{
    const E *first;
    unsigned long count;

  public:
    unsigned long size() const
    {
        return count;
    }
    const E *begin() const
    {
        return first;
    }
    const E *end() const
    {
        return first + count;
    }
};
} // namespace std
namespace case1
{
template<class T>struct A{T m;int g(){int s=0;for(auto&e:{A{1},A{5}})s+=e.m;return s;}}; 
int run(){return A<int>{1}.g();}
}
namespace case2
{
template<class T>struct A{T m;int g(){int s=0;auto l={A{1},A{5}};for(auto&e:l)s+=e.m;return s;}}; 
int run(){return A<int>{1}.g();}
}
namespace case3
{
template<class T>struct A{T m;A(T t):m(t){}int g(){int s=0;for(auto&e:{A(1),A(5)})s+=e.m;return s;}}; 
int run(){return A<int>{1}.g();}
}
namespace case4
{
template<class T>struct A{T m;int g(){int s=0;for(auto&e:std::initializer_list<A>{A{1},A{5}})s+=e.m;return s;}}; 
int run(){return A<int>{1}.g();}
}
namespace case5
{
template<class T>struct A{T m;int g(){int s=0;for(auto e:{this,this})s+=e->m;return s;}}; 
int run(){return A<int>{2}.g();}
}
namespace case6
{
template<class T>struct A{T m;int h(std::initializer_list<A>l){return l.size();}int g(){return h({A{1},A{5}});}}; 
int run(){return A<int>{1}.g();}
}
namespace case7
{
template<class T>int f(T t){struct L{T m;};int s=0;for(auto&e:{L{1},L{5}})s+=e.m;auto l={L{2}};return s+l.size();} 
int run(){return f(1);}
}
namespace case8
{
template<class T>struct A{T m;struct N{T n;};int g(){int s=0;for(auto&e:{N{1},N{5}})s+=e.n;auto x={&m};return s+**x.begin();}}; 
int run(){return A<int>{1}.g();}
}
namespace case9
{
template<class T>struct A{T m;enum E{x=1,y};int g(){int s=0;for(auto e:{x,y})s+=e;for(auto e:{E::x,E::y})s+=e;for(auto p:{&A::g})s+=1;auto l={A::x};return s+l.size();}}; 
int run(){return A<int>{1}.g();}
}
int main()
{
    if (case1::run() != 6)
        return 1;
    if (case2::run() != 6)
        return 2;
    if (case3::run() != 6)
        return 3;
    if (case4::run() != 6)
        return 4;
    if (case5::run() != 4)
        return 5;
    if (case6::run() != 2)
        return 6;
    if (case7::run() != 7)
        return 7;
    if (case8::run() != 7)
        return 8;
    if (case9::run() != 8)
        return 9;
}
