/* rust-run-edition: 2024 */
/* rust-run-target: aarch64 */
use std::arch::{asm, global_asm, naked_asm};

static COUNT: u32 = 77;
#[cfg(not(target_vendor = "apple"))]
global_asm!(".globl my_three", "my_three:", "mov w0, #{}", "ret", const 1 + 2);
#[cfg(target_vendor = "apple")]
global_asm!(".globl _my_three", "_my_three:", "mov w0, #{}", "ret", const 1 + 2);
unsafe extern "C" { safe fn my_three() -> i32; }

#[unsafe(naked)]
extern "C" fn sum3(a: u64, b: u64, c: u64) -> u64 {
    naked_asm!("add x0, x0, x1", "add x0, x0, x2", "add x0, x0, #{}", "ret", const 1000)
}
extern "C" fn twice(x: u64) -> u64 { println!("twice {x}"); x * 2 }

fn add<const N: u64>(x: u64) -> u64 {
    let y: u64;
    unsafe { asm!("add {}, {}, #{}", out(reg) y, in(reg) x, const N, options(pure, nomem, nostack)); }
    y
}
fn classify(x: i64) -> &'static str {
    unsafe {
        asm!("tbnz {0}, #63, {1}", "cbz {0}, {2}", in(reg) x,
            label { return "negative"; }, label { return "zero"; });
    }
    "positive"
}
fn main() {
    println!("{} {}", add::<5>(10), add::<100>(1));
    println!("{} {}", my_three(), sum3(1, 2, 3));
    let r: u64;
    unsafe { asm!("bl {f}", f = sym twice, inlateout("x0") 21u64 => r, clobber_abi("C")); }
    println!("{r}");
    let c: u32;
    unsafe { asm!("adrp {0}, {1}", "ldr {0:w}, [{0}, :lo12:{1}]", out(reg) c, sym COUNT); }
    println!("{c}");
    for x in [-1, 0, 1] { println!("{}", classify(x)); }
    let (f, v): (f64, f32);
    unsafe { asm!("fadd {0:d}, {1:d}, {1:d}", "fmov {2:s}, #1.0", out(vreg) f, in(vreg) 1.25f64, out(vreg) v); }
    println!("{f} {v}");
    let kept = add::<7>(1);
    let q: u64;
    unsafe { asm!("mov x20, #9", "mov v9.d[0], x20", "add {}, x20, x16", out(reg) q, out("x20") _, out("v9") _, in("x16") 7u64); }
    println!("{q} {kept}");
    let mut a = [1u8, 2, 3];
    unsafe { asm!("add {0:w}, {0:w}, #255", inout(reg) a[1]); }
    println!("{a:?}");
    let (l, h): (u64, u64);
    unsafe { asm!("mul {0}, {2}, {3}", "umulh {1}, {2}, {3}", out(reg) l, lateout(reg) h, in(reg) u64::MAX, in(reg) 3u64); }
    println!("{l} {h}");
}
