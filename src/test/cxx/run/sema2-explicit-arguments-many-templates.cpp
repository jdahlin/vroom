/* cxx-run-flags: -std=c++20 -fsema2 */
/* sema2: [temp.arg.explicit]/3: explicit arguments read for each of the
   many templates of one name, as <tuple>s get */
namespace n {
template<int I> int get(int (&)[1]) { return I + 1; }
template<int I> int get(int (&)[2]) { return I + 2; }
template<int I> int get(int (&)[3]) { return I + 3; }
template<int I> int get(int (&)[4]) { return I + 4; }
template<int I> int get(int (&)[5]) { return I + 5; }
template<int I> int get(int (&)[6]) { return I + 6; }
template<int I> int get(int (&)[7]) { return I + 7; }
template<int I> int get(int (&)[8]) { return I + 8; }
template<int I> int get(int (&)[9]) { return I + 9; }
template<int I> int get(int (&)[10]) { return I + 10; }
template<int I> int get(int (&)[11]) { return I + 11; }
template<int I> int get(int (&)[12]) { return I + 12; }
template<int I> int get(int (&)[13]) { return I + 13; }
template<int I> int get(int (&)[14]) { return I + 14; }
template<int I> int get(int (&)[15]) { return I + 15; }
template<int I> int get(int (&)[16]) { return I + 16; }
template<int I> int get(int (&)[17]) { return I + 17; }
template<int I> int get(int (&)[18]) { return I + 18; }
template<int I> int get(int (&)[19]) { return I + 19; }
template<int I> int get(int (&)[20]) { return I + 20; }
template<int I> int get(int (&)[21]) { return I + 21; }
template<int I> int get(int (&)[22]) { return I + 22; }
template<int I> int get(int (&)[23]) { return I + 23; }
template<int I> int get(int (&)[24]) { return I + 24; }
template<int I> int get(int (&)[25]) { return I + 25; }
template<int I> int get(int (&)[26]) { return I + 26; }
template<int I> int get(int (&)[27]) { return I + 27; }
template<int I> int get(int (&)[28]) { return I + 28; }
template<int I> int get(int (&)[29]) { return I + 29; }
template<int I> int get(int (&)[30]) { return I + 30; }
}
int main() { int a[20] = {}; return n::get<1>(a) - 21; }
