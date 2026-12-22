/* diag-vxx-flags: -std=c++20 -fsema2 */
/* [dcl.attr.nouniqueaddr]/1: "The attribute may appertain to a non-static
   data member other than a bit-field."; [dcl.align]/1: an alignment-specifier
   "shall not be applied to a bit-field" */
struct Members {
    [[no_unique_address]] int bits : 3;
    alignas(8) int aligned : 3;
    int after [[no_unique_address]] : 3;
};
[[no_unique_address]] void function();
