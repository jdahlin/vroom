/* cxx-run-flags: -std=c++20 -fsema2 */
// [temp.constr.order]/1: subsumption between associated constraints whose
// normal forms are exponential in either form, wide, deep, and named twice
// over by their concepts
template<class T, int I> concept A = sizeof(T) + I > 0;
template<class T, int I> concept B = sizeof(T) + I > 1000;
template<class T> concept Every =
    (A<T, 0> || B<T, 0>) &&
    (A<T, 1> || B<T, 1>) &&
    (A<T, 2> || B<T, 2>) &&
    (A<T, 3> || B<T, 3>) &&
    (A<T, 4> || B<T, 4>) &&
    (A<T, 5> || B<T, 5>) &&
    (A<T, 6> || B<T, 6>) &&
    (A<T, 7> || B<T, 7>) &&
    (A<T, 8> || B<T, 8>) &&
    (A<T, 9> || B<T, 9>) &&
    (A<T, 10> || B<T, 10>) &&
    (A<T, 11> || B<T, 11>) &&
    (A<T, 12> || B<T, 12>) &&
    (A<T, 13> || B<T, 13>) &&
    (A<T, 14> || B<T, 14>) &&
    (A<T, 15> || B<T, 15>) &&
    (A<T, 16> || B<T, 16>) &&
    (A<T, 17> || B<T, 17>) &&
    (A<T, 18> || B<T, 18>) &&
    (A<T, 19> || B<T, 19>) &&
    (A<T, 20> || B<T, 20>) &&
    (A<T, 21> || B<T, 21>) &&
    (A<T, 22> || B<T, 22>) &&
    (A<T, 23> || B<T, 23>);
template<class T> concept Some =
    (B<T, 0> && A<T, 0>) ||
    (B<T, 1> && A<T, 1>) ||
    (B<T, 2> && A<T, 2>) ||
    (B<T, 3> && A<T, 3>) ||
    (B<T, 4> && A<T, 4>) ||
    (B<T, 5> && A<T, 5>) ||
    (B<T, 6> && A<T, 6>) ||
    (B<T, 7> && A<T, 7>) ||
    (B<T, 8> && A<T, 8>) ||
    (B<T, 9> && A<T, 9>) ||
    (B<T, 10> && A<T, 10>) ||
    (B<T, 11> && A<T, 11>) ||
    (B<T, 12> && A<T, 12>) ||
    (B<T, 13> && A<T, 13>) ||
    (B<T, 14> && A<T, 14>) ||
    (B<T, 15> && A<T, 15>) ||
    (B<T, 16> && A<T, 16>) ||
    (B<T, 17> && A<T, 17>) ||
    (B<T, 18> && A<T, 18>) ||
    (B<T, 19> && A<T, 19>) ||
    (B<T, 20> && A<T, 20>) ||
    (B<T, 21> && A<T, 21>) ||
    (B<T, 22> && A<T, 22>) ||
    (B<T, 23> && A<T, 23>);
template<class T> concept Majority =
    (A<T, 0> && A<T, 1> && A<T, 2> && A<T, 3>) ||
    (A<T, 0> && A<T, 1> && A<T, 2> && A<T, 4>) ||
    (A<T, 0> && A<T, 1> && A<T, 2> && A<T, 5>) ||
    (A<T, 0> && A<T, 1> && A<T, 2> && A<T, 6>) ||
    (A<T, 0> && A<T, 1> && A<T, 2> && A<T, 7>) ||
    (A<T, 0> && A<T, 1> && A<T, 3> && A<T, 4>) ||
    (A<T, 0> && A<T, 1> && A<T, 3> && A<T, 5>) ||
    (A<T, 0> && A<T, 1> && A<T, 3> && A<T, 6>) ||
    (A<T, 0> && A<T, 1> && A<T, 3> && A<T, 7>) ||
    (A<T, 0> && A<T, 1> && A<T, 4> && A<T, 5>) ||
    (A<T, 0> && A<T, 1> && A<T, 4> && A<T, 6>) ||
    (A<T, 0> && A<T, 1> && A<T, 4> && A<T, 7>) ||
    (A<T, 0> && A<T, 1> && A<T, 5> && A<T, 6>) ||
    (A<T, 0> && A<T, 1> && A<T, 5> && A<T, 7>) ||
    (A<T, 0> && A<T, 1> && A<T, 6> && A<T, 7>) ||
    (A<T, 0> && A<T, 2> && A<T, 3> && A<T, 4>) ||
    (A<T, 0> && A<T, 2> && A<T, 3> && A<T, 5>) ||
    (A<T, 0> && A<T, 2> && A<T, 3> && A<T, 6>) ||
    (A<T, 0> && A<T, 2> && A<T, 3> && A<T, 7>) ||
    (A<T, 0> && A<T, 2> && A<T, 4> && A<T, 5>) ||
    (A<T, 0> && A<T, 2> && A<T, 4> && A<T, 6>) ||
    (A<T, 0> && A<T, 2> && A<T, 4> && A<T, 7>) ||
    (A<T, 0> && A<T, 2> && A<T, 5> && A<T, 6>) ||
    (A<T, 0> && A<T, 2> && A<T, 5> && A<T, 7>) ||
    (A<T, 0> && A<T, 2> && A<T, 6> && A<T, 7>) ||
    (A<T, 0> && A<T, 3> && A<T, 4> && A<T, 5>) ||
    (A<T, 0> && A<T, 3> && A<T, 4> && A<T, 6>) ||
    (A<T, 0> && A<T, 3> && A<T, 4> && A<T, 7>) ||
    (A<T, 0> && A<T, 3> && A<T, 5> && A<T, 6>) ||
    (A<T, 0> && A<T, 3> && A<T, 5> && A<T, 7>) ||
    (A<T, 0> && A<T, 3> && A<T, 6> && A<T, 7>) ||
    (A<T, 0> && A<T, 4> && A<T, 5> && A<T, 6>) ||
    (A<T, 0> && A<T, 4> && A<T, 5> && A<T, 7>) ||
    (A<T, 0> && A<T, 4> && A<T, 6> && A<T, 7>) ||
    (A<T, 0> && A<T, 5> && A<T, 6> && A<T, 7>) ||
    (A<T, 1> && A<T, 2> && A<T, 3> && A<T, 4>) ||
    (A<T, 1> && A<T, 2> && A<T, 3> && A<T, 5>) ||
    (A<T, 1> && A<T, 2> && A<T, 3> && A<T, 6>) ||
    (A<T, 1> && A<T, 2> && A<T, 3> && A<T, 7>) ||
    (A<T, 1> && A<T, 2> && A<T, 4> && A<T, 5>) ||
    (A<T, 1> && A<T, 2> && A<T, 4> && A<T, 6>) ||
    (A<T, 1> && A<T, 2> && A<T, 4> && A<T, 7>) ||
    (A<T, 1> && A<T, 2> && A<T, 5> && A<T, 6>) ||
    (A<T, 1> && A<T, 2> && A<T, 5> && A<T, 7>) ||
    (A<T, 1> && A<T, 2> && A<T, 6> && A<T, 7>) ||
    (A<T, 1> && A<T, 3> && A<T, 4> && A<T, 5>) ||
    (A<T, 1> && A<T, 3> && A<T, 4> && A<T, 6>) ||
    (A<T, 1> && A<T, 3> && A<T, 4> && A<T, 7>) ||
    (A<T, 1> && A<T, 3> && A<T, 5> && A<T, 6>) ||
    (A<T, 1> && A<T, 3> && A<T, 5> && A<T, 7>) ||
    (A<T, 1> && A<T, 3> && A<T, 6> && A<T, 7>) ||
    (A<T, 1> && A<T, 4> && A<T, 5> && A<T, 6>) ||
    (A<T, 1> && A<T, 4> && A<T, 5> && A<T, 7>) ||
    (A<T, 1> && A<T, 4> && A<T, 6> && A<T, 7>) ||
    (A<T, 1> && A<T, 5> && A<T, 6> && A<T, 7>) ||
    (A<T, 2> && A<T, 3> && A<T, 4> && A<T, 5>) ||
    (A<T, 2> && A<T, 3> && A<T, 4> && A<T, 6>) ||
    (A<T, 2> && A<T, 3> && A<T, 4> && A<T, 7>) ||
    (A<T, 2> && A<T, 3> && A<T, 5> && A<T, 6>) ||
    (A<T, 2> && A<T, 3> && A<T, 5> && A<T, 7>) ||
    (A<T, 2> && A<T, 3> && A<T, 6> && A<T, 7>) ||
    (A<T, 2> && A<T, 4> && A<T, 5> && A<T, 6>) ||
    (A<T, 2> && A<T, 4> && A<T, 5> && A<T, 7>) ||
    (A<T, 2> && A<T, 4> && A<T, 6> && A<T, 7>) ||
    (A<T, 2> && A<T, 5> && A<T, 6> && A<T, 7>) ||
    (A<T, 3> && A<T, 4> && A<T, 5> && A<T, 6>) ||
    (A<T, 3> && A<T, 4> && A<T, 5> && A<T, 7>) ||
    (A<T, 3> && A<T, 4> && A<T, 6> && A<T, 7>) ||
    (A<T, 3> && A<T, 5> && A<T, 6> && A<T, 7>) ||
    (A<T, 4> && A<T, 5> && A<T, 6> && A<T, 7>);
template<class T> concept Wide =
    A<T, 0> ||
    A<T, 1> ||
    A<T, 2> ||
    A<T, 3> ||
    A<T, 4> ||
    A<T, 5> ||
    A<T, 6> ||
    A<T, 7> ||
    A<T, 8> ||
    A<T, 9> ||
    A<T, 10> ||
    A<T, 11> ||
    A<T, 12> ||
    A<T, 13> ||
    A<T, 14> ||
    A<T, 15> ||
    A<T, 16> ||
    A<T, 17> ||
    A<T, 18> ||
    A<T, 19> ||
    A<T, 20> ||
    A<T, 21> ||
    A<T, 22> ||
    A<T, 23> ||
    A<T, 24> ||
    A<T, 25> ||
    A<T, 26> ||
    A<T, 27> ||
    A<T, 28> ||
    A<T, 29> ||
    A<T, 30> ||
    A<T, 31> ||
    A<T, 32> ||
    A<T, 33> ||
    A<T, 34> ||
    A<T, 35> ||
    A<T, 36> ||
    A<T, 37> ||
    A<T, 38> ||
    A<T, 39> ||
    A<T, 40> ||
    A<T, 41> ||
    A<T, 42> ||
    A<T, 43> ||
    A<T, 44> ||
    A<T, 45> ||
    A<T, 46> ||
    A<T, 47> ||
    A<T, 48> ||
    A<T, 49> ||
    A<T, 50> ||
    A<T, 51> ||
    A<T, 52> ||
    A<T, 53> ||
    A<T, 54> ||
    A<T, 55> ||
    A<T, 56> ||
    A<T, 57> ||
    A<T, 58> ||
    A<T, 59> ||
    A<T, 60> ||
    A<T, 61> ||
    A<T, 62> ||
    A<T, 63> ||
    A<T, 64> ||
    A<T, 65> ||
    A<T, 66> ||
    A<T, 67> ||
    A<T, 68> ||
    A<T, 69> ||
    A<T, 70> ||
    A<T, 71> ||
    A<T, 72> ||
    A<T, 73> ||
    A<T, 74> ||
    A<T, 75> ||
    A<T, 76> ||
    A<T, 77> ||
    A<T, 78> ||
    A<T, 79> ||
    A<T, 80> ||
    A<T, 81> ||
    A<T, 82> ||
    A<T, 83> ||
    A<T, 84> ||
    A<T, 85> ||
    A<T, 86> ||
    A<T, 87> ||
    A<T, 88> ||
    A<T, 89> ||
    A<T, 90> ||
    A<T, 91> ||
    A<T, 92> ||
    A<T, 93> ||
    A<T, 94> ||
    A<T, 95> ||
    A<T, 96> ||
    A<T, 97> ||
    A<T, 98> ||
    A<T, 99> ||
    A<T, 100> ||
    A<T, 101> ||
    A<T, 102> ||
    A<T, 103> ||
    A<T, 104> ||
    A<T, 105> ||
    A<T, 106> ||
    A<T, 107> ||
    A<T, 108> ||
    A<T, 109> ||
    A<T, 110> ||
    A<T, 111> ||
    A<T, 112> ||
    A<T, 113> ||
    A<T, 114> ||
    A<T, 115> ||
    A<T, 116> ||
    A<T, 117> ||
    A<T, 118> ||
    A<T, 119> ||
    A<T, 120> ||
    A<T, 121> ||
    A<T, 122> ||
    A<T, 123> ||
    A<T, 124> ||
    A<T, 125> ||
    A<T, 126> ||
    A<T, 127> ||
    A<T, 128> ||
    A<T, 129> ||
    A<T, 130> ||
    A<T, 131> ||
    A<T, 132> ||
    A<T, 133> ||
    A<T, 134> ||
    A<T, 135> ||
    A<T, 136> ||
    A<T, 137> ||
    A<T, 138> ||
    A<T, 139> ||
    A<T, 140> ||
    A<T, 141> ||
    A<T, 142> ||
    A<T, 143> ||
    A<T, 144> ||
    A<T, 145> ||
    A<T, 146> ||
    A<T, 147> ||
    A<T, 148> ||
    A<T, 149> ||
    A<T, 150> ||
    A<T, 151> ||
    A<T, 152> ||
    A<T, 153> ||
    A<T, 154> ||
    A<T, 155> ||
    A<T, 156> ||
    A<T, 157> ||
    A<T, 158> ||
    A<T, 159> ||
    A<T, 160> ||
    A<T, 161> ||
    A<T, 162> ||
    A<T, 163> ||
    A<T, 164> ||
    A<T, 165> ||
    A<T, 166> ||
    A<T, 167> ||
    A<T, 168> ||
    A<T, 169> ||
    A<T, 170> ||
    A<T, 171> ||
    A<T, 172> ||
    A<T, 173> ||
    A<T, 174> ||
    A<T, 175> ||
    A<T, 176> ||
    A<T, 177> ||
    A<T, 178> ||
    A<T, 179> ||
    A<T, 180> ||
    A<T, 181> ||
    A<T, 182> ||
    A<T, 183> ||
    A<T, 184> ||
    A<T, 185> ||
    A<T, 186> ||
    A<T, 187> ||
    A<T, 188> ||
    A<T, 189> ||
    A<T, 190> ||
    A<T, 191> ||
    A<T, 192> ||
    A<T, 193> ||
    A<T, 194> ||
    A<T, 195> ||
    A<T, 196> ||
    A<T, 197> ||
    A<T, 198> ||
    A<T, 199>;
template<class T> concept D0 = sizeof(T) > 1;
template<class T> concept D1 = D0<T> && D0<T>;
template<class T> concept D2 = D1<T> && D1<T>;
template<class T> concept D3 = D2<T> && D2<T>;
template<class T> concept D4 = D3<T> && D3<T>;
template<class T> concept D5 = D4<T> && D4<T>;
template<class T> concept D6 = D5<T> && D5<T>;
template<class T> concept D7 = D6<T> && D6<T>;
template<class T> concept D8 = D7<T> && D7<T>;
template<class T> concept D9 = D8<T> && D8<T>;
template<class T> concept D10 = D9<T> && D9<T>;
template<class T> concept D11 = D10<T> && D10<T>;
template<class T> concept D12 = D11<T> && D11<T>;
template<class T> concept D13 = D12<T> && D12<T>;
template<class T> concept D14 = D13<T> && D13<T>;
template<class T> concept D15 = D14<T> && D14<T>;
template<class T> concept D16 = D15<T> && D15<T>;
template<class T> concept D17 = D16<T> && D16<T>;
template<class T> concept D18 = D17<T> && D17<T>;
template<class T> concept D19 = D18<T> && D18<T>;
template<class T> concept D20 = D19<T> && D19<T>;
template<class T> concept D21 = D20<T> && D20<T>;
template<class T> concept D22 = D21<T> && D21<T>;
template<class T> concept D23 = D22<T> && D22<T>;
template<class T> concept D24 = D23<T> && D23<T>;
template<class T> concept D25 = D24<T> && D24<T>;
template<class T> concept D26 = D25<T> && D25<T>;
template<class T> concept D27 = D26<T> && D26<T>;
template<class T> concept D28 = D27<T> && D27<T>;
template<class T> concept D29 = D28<T> && D28<T>;
template<class T> concept D30 = D29<T> && D29<T>;
template<class T> concept D31 = D30<T> && D30<T>;
template<class T> concept D32 = D31<T> && D31<T>;
template<class T> concept D33 = D32<T> && D32<T>;
template<class T> concept D34 = D33<T> && D33<T>;
template<class T> concept D35 = D34<T> && D34<T>;
template<class T> concept D36 = D35<T> && D35<T>;
template<class T> concept D37 = D36<T> && D36<T>;
template<class T> concept D38 = D37<T> && D37<T>;
template<class T> concept D39 = D38<T> && D38<T>;
template<class T> concept D40 = D39<T> && D39<T>;
template<class T> concept F0 = sizeof(T) > 1;
template<class T> concept F1 =
    (F0<T> || B<T, 1>) && (F0<T> || B<T, 2>);
template<class T> concept F2 =
    (F1<T> || B<T, 1>) && (F1<T> || B<T, 2>);
template<class T> concept F3 =
    (F2<T> || B<T, 1>) && (F2<T> || B<T, 2>);
template<class T> concept F4 =
    (F3<T> || B<T, 1>) && (F3<T> || B<T, 2>);
template<class T> concept F5 =
    (F4<T> || B<T, 1>) && (F4<T> || B<T, 2>);
template<class T> concept F6 =
    (F5<T> || B<T, 1>) && (F5<T> || B<T, 2>);
template<class T> concept F7 =
    (F6<T> || B<T, 1>) && (F6<T> || B<T, 2>);
template<class T> concept F8 =
    (F7<T> || B<T, 1>) && (F7<T> || B<T, 2>);
template<class T> concept F9 =
    (F8<T> || B<T, 1>) && (F8<T> || B<T, 2>);
template<class T> concept F10 =
    (F9<T> || B<T, 1>) && (F9<T> || B<T, 2>);
template<class T> concept F11 =
    (F10<T> || B<T, 1>) && (F10<T> || B<T, 2>);
template<class T> concept F12 =
    (F11<T> || B<T, 1>) && (F11<T> || B<T, 2>);
template<class T> concept F13 =
    (F12<T> || B<T, 1>) && (F12<T> || B<T, 2>);
template<class T> concept F14 =
    (F13<T> || B<T, 1>) && (F13<T> || B<T, 2>);
template<class T> concept E0 = A<T, 0>;
template<class T> concept E1 = E0<T> && (A<T, 1> || B<T, 1>);
template<class T> concept E2 = E1<T> && (A<T, 2> || B<T, 2>);
template<class T> concept E3 = E2<T> && (A<T, 3> || B<T, 3>);
template<class T> concept E4 = E3<T> && (A<T, 4> || B<T, 4>);
template<class T> concept E5 = E4<T> && (A<T, 5> || B<T, 5>);
template<class T> concept E6 = E5<T> && (A<T, 6> || B<T, 6>);
template<class T> concept E7 = E6<T> && (A<T, 7> || B<T, 7>);
template<class T> concept E8 = E7<T> && (A<T, 8> || B<T, 8>);
template<class T> concept E9 = E8<T> && (A<T, 9> || B<T, 9>);
template<class T> concept E10 = E9<T> && (A<T, 10> || B<T, 10>);
template<class T> concept E11 = E10<T> && (A<T, 11> || B<T, 11>);
template<class T> concept E12 = E11<T> && (A<T, 12> || B<T, 12>);
template<class T> concept E13 = E12<T> && (A<T, 13> || B<T, 13>);
template<class T> concept E14 = E13<T> && (A<T, 14> || B<T, 14>);
template<class T> concept E15 = E14<T> && (A<T, 15> || B<T, 15>);
template<class T> concept E16 = E15<T> && (A<T, 16> || B<T, 16>);
template<class T> concept E17 = E16<T> && (A<T, 17> || B<T, 17>);
template<class T> concept E18 = E17<T> && (A<T, 18> || B<T, 18>);
template<class T> concept E19 = E18<T> && (A<T, 19> || B<T, 19>);
template<class T> concept E20 = E19<T> && (A<T, 20> || B<T, 20>);
template<class T> concept E21 = E20<T> && (A<T, 21> || B<T, 21>);
template<class T> concept E22 = E21<T> && (A<T, 22> || B<T, 22>);
template<class T> concept E23 = E22<T> && (A<T, 23> || B<T, 23>);
template<class T> concept E24 = E23<T> && (A<T, 24> || B<T, 24>);
template<class T> concept E25 = E24<T> && (A<T, 25> || B<T, 25>);
template<class T> concept E26 = E25<T> && (A<T, 26> || B<T, 26>);
template<class T> concept E27 = E26<T> && (A<T, 27> || B<T, 27>);
template<class T> concept E28 = E27<T> && (A<T, 28> || B<T, 28>);
template<class T> concept E29 = E28<T> && (A<T, 29> || B<T, 29>);
template<class T> concept E30 = E29<T> && (A<T, 30> || B<T, 30>);
template<class T>
    requires Every<T>
int f(T)
{
    return 1;
}
template<class T>
    requires (Every<T> && D0<T>)
int f(T)
{
    return 2;
}
template<class T>
    requires Some<T>
int g(T)
{
    return 3;
}
template<class T>
    requires (Some<T> || D0<T>)
int g(T)
{
    return 4;
}
template<class T>
    requires D40<T>
int h(T)
{
    return 5;
}
template<class T>
    requires (D40<T> && Every<T>)
int h(T)
{
    return 6;
}
template<class T>
    requires Majority<T>
int i(T)
{
    return 7;
}
template<class T>
    requires (Majority<T> && B<T, 500>)
int i(T)
{
    return 8;
}
template<class T>
    requires Wide<T>
int j(T)
{
    return 9;
}
template<class T>
    requires (Wide<T> && D0<T>)
int j(T)
{
    return 10;
}
template<class T>
    requires E30<T>
int k(T)
{
    return 11;
}
template<class T>
    requires (E30<T> && D0<T>)
int k(T)
{
    return 12;
}
template<class T>
    requires F14<T>
int l(T)
{
    return 13;
}
template<class T>
    requires (F14<T> && D40<T>)
int l(T)
{
    return 14;
}
struct Big
{
    char c[2000];
};
int main()
{
    if (f(1L) != 2)
        return 1;
    if (g(Big{}) != 3)
        return 2;
    if (h(1L) != 6)
        return 3;
    if (i(Big{}) != 8)
        return 4;
    if (j(1L) != 10)
        return 5;
    if (k(1L) != 12)
        return 6;
    if (l(1L) != 14)
        return 7;
    return 0;
}
