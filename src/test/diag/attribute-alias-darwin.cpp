/* diag-vxx-flags: -std=c++20 --target=arm64-apple-macos14 */
/* [ext:gnu_attributes] alias("symbol"): Mach-O has none */
int f();
int a() __attribute__((alias("f")));
