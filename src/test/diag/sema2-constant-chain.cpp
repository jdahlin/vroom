/* diag-vxx-flags: -std=c++20 -fsema2 */
/* sema2: a chain of const variables whose first initializer is not a
   constant expression: each is evaluated once, and a read of the last
   still has clang's note */
int f();
const int n0 = f();
const int n1 = n0 + n0;
const int n2 = n1 + n1;
const int n3 = n2 + n2;
const int n4 = n3 + n3;
const int n5 = n4 + n4;
const int n6 = n5 + n5;
const int n7 = n6 + n6;
const int n8 = n7 + n7;
const int n9 = n8 + n8;
const int n10 = n9 + n9;
const int n11 = n10 + n10;
const int n12 = n11 + n11;
const int n13 = n12 + n12;
const int n14 = n13 + n13;
const int n15 = n14 + n14;
const int n16 = n15 + n15;
const int n17 = n16 + n16;
const int n18 = n17 + n17;
const int n19 = n18 + n18;
const int n20 = n19 + n19;
const int n21 = n20 + n20;
const int n22 = n21 + n21;
const int n23 = n22 + n22;
const int n24 = n23 + n23;
const int n25 = n24 + n24;
const int n26 = n25 + n25;
const int n27 = n26 + n26;
const int n28 = n27 + n27;
const int n29 = n28 + n28;
const int n30 = n29 + n29;
const int n31 = n30 + n30;
const int n32 = n31 + n31;
const int n33 = n32 + n32;
const int n34 = n33 + n33;
const int n35 = n34 + n34;
const int n36 = n35 + n35;
const int n37 = n36 + n36;
const int n38 = n37 + n37;
const int n39 = n38 + n38;
const int n40 = n39 + n39;
constexpr int m = n40;
constexpr int k = n39 + n40;
