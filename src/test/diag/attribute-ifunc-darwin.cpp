/* diag-vxx-flags: -std=c++20 --target=arm64-apple-macos14 */
/* [ext:gnu_attributes] ifunc("symbol"): ELF's alone */
int a() __attribute__((ifunc("choose")));
