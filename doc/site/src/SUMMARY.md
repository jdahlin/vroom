# Summary

[Introduction](introduction.md)

# Using vroom

- [Getting started](getting-started.md)
- [Command-line options](options.md)
  - [How far options are supported](option-support.md)
  - [Optimization](OPTIMIZATION.md)
- [Diagnostics](diagnostics.md)
  - [An expected token is missing](diag/err_expected.md)
  - [An `#include`d file is not found](diag/err_pp_file_not_found.md)
  - [`.` used on a pointer, or `->` on a structure](diag/err_typecheck_member_reference_suggestion.md)
  - [Use of an undeclared identifier](diag/err_undeclared_var_use.md)
  - [Call to an undeclared function](diag/ext_implicit_function_decl_c99.md)
  - [Integer converted to a pointer](diag/ext_typecheck_convert_int_pointer.md)
  - [A comparison of a variable with itself](diag/warn_comparison_always.md)
  - [An assignment used as a condition](diag/warn_condition_is_assignment.md)
  - [The end of a non-void function is reachable](diag/warn_falloff_nonvoid.md)
  - [A `printf` argument of the wrong type](diag/warn_format_conversion_argument_type_mismatch.md)
  - [A constant that does not fit its destination](diag/warn_impcast_integer_precision_constant.md)
  - [An unused variable](diag/warn_unused_variable.md)
- [Building projects with vbuild](vbuild.md)
- [The assembler and the linker](assembler-linker.md)

# Compatibility

- [Platforms](platforms.md)
- [Language standards](language-standards.md)
- [Compared with clang](comparison.md)
- [Programs it builds](programs.md)
- [Known problems and reporting bugs](problems.md)

# Working on vroom

- [Building and testing](BUILDING.md)
- [What is implemented](STATUS.md)
- [Specifications vroom follows](STANDARDS.md)
- [The VIR format](SPEC-vir.md)
