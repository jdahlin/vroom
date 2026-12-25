/* diag-vxx-flags: -std=c++20 -fsema2 --target=x86_64-pc-windows-msvc */
/* [class.bit]/1: "the extra bits are padding bits", which Microsoft's
   compiler, and clang for its ABI, do not take */
struct A {
    int n : 40;
    int : 33;
    bool b : 8;
    bool c : 9;
};
