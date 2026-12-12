// RUN: %clang_cc1 -std=c++98 -fsyntax-only -verify %s
// [ext.clang] function multiversioning ([impl.clang] AArch64 FMV): each
// target_version of a function is defined once, beside its other
// versions; the same version again is a redefinition.
__attribute__((target_version("fp16")))
static int used_fmv(void) { return 1; }
__attribute__((target_version("fp16fml+dotprod")))
static int used_fmv(void) { return 2; }
__attribute__((target_version("default")))
static int used_fmv(void) { return 0; }
int user(void) { return used_fmv(); }

__attribute__((target_version("sve"))) int twice(void) { return 1; } // expected-note {{previous definition is here}}
__attribute__((target_version("sve"))) int twice(void) { return 2; } // expected-error {{redefinition of 'twice'}}
