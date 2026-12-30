/* rust-run-edition: 2024 */
/* rust-run-target: x86_64 */
use std::arch::asm;
use std::arch::global_asm;
static COUNT: u32 = 77;
extern "C" fn twice(x: u64) -> u64 { x * 2 }
global_asm!("
.globl my_three
my_three:
    mov eax, {}
    ret", const 1 + 2);
unsafe extern "C" { fn my_three() -> i32; }
fn add<const N: u64>(x: u64) -> u64 {
    let y: u64;
    unsafe { asm!("lea {}, [{} + {}]", out(reg) y, in(reg) x, const N, options(pure, nomem, nostack)); }
    y
}
fn cpuid() -> u32 {
    let a: u32;
    unsafe { asm!("push rbx", "cpuid", "pop rbx", inout("eax") 0 => a, out("ecx") _, out("edx") _); }
    a
}
fn main() {
    println!("{} {}", add::<5>(10), add::<100>(1));
    let mut x: u64 = 3;
    unsafe { asm!("add {0}, {1}", "add {0}, 1", inout(reg) x, in(reg) 4u64); }
    println!("{x}");
    println!("{}", cpuid() > 0);
    println!("{}", unsafe { my_three() });
    let c: u32;
    unsafe { asm!("mov {0:e}, dword ptr [rip + {1}]", out(reg) c, sym COUNT); }
    println!("{c}");
    let r: u64;
    unsafe { asm!("call {f}", f = sym twice, in("rdi") 21u64, lateout("rax") r, clobber_abi("C")); }
    println!("{r}");
    let (a, b): (u8, f64);
    unsafe { asm!("mov {}, 200", "movsd {}, {}", out(reg_byte) a, out(xmm_reg) b, in(xmm_reg) 2.5f64); }
    println!("{a} {b}");
    let mut arr = [1u32, 2, 3];
    unsafe { asm!("inc dword ptr [{}]", in(reg) &mut arr[1]); }
    unsafe { asm!("movl $5, ({0})", in(reg) arr.as_mut_ptr(), options(att_syntax)); }
    println!("{arr:?}");
    let q: u64;
    unsafe { asm!("mov r12, 9", "lea {}, [r12 + r10]", out(reg) q, out("r12") _, in("r10") 7u64); }
    println!("{q}");
    let (l, h): (u64, u64);
    unsafe { asm!("mul {}", in(reg) u64::MAX, inlateout("rax") 3u64 => l, lateout("rdx") h); }
    println!("{l} {h}");
}
