/* diag-vxx-flags: -std=c++20 -fsema2 --target=aarch64-linux-gnu */
/* sema2: [impl.clang]: the special register names of __builtin_arm_rsr64 */
unsigned long long a() { return __builtin_arm_rsr64("cntvct_el0"); }
unsigned long long b() { return __builtin_arm_rsr64("s3_3_c13_c0_2"); }
unsigned long long c() { return __builtin_arm_rsr64("3:3:13:0:2"); }
unsigned long long d() { return __builtin_arm_rsr64("o3:3:c13:c0:2"); }
unsigned long long e() { return __builtin_arm_rsr64("3:9:13:0:2"); }
unsigned long long f() { return __builtin_arm_rsr64("3:3:13:0"); }
