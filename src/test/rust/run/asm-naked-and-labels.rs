/* rust-run-needs: std */
/* rust-run-edition: 2024 */
/* rust-run-target: x86_64 */
#![feature(asm_goto_with_outputs)]
use std::arch::{asm, naked_asm, global_asm};
use std::mem::MaybeUninit;

#[unsafe(naked)]
#[unsafe(no_mangle)]
extern "C" fn sum3(a: u64, b: u64, c: u64) -> u64 {
    naked_asm!("lea rax, [rdi + rsi]", "add rax, rdx", "add rax, {}", "ret", const 1000)
}
#[unsafe(naked)]
extern "C" fn generic<T: Name>(x: i32) -> i32 {
    naked_asm!("push rax", "call {}", "pop rcx", "ret", sym <T as Name>::shown)
}
trait Name { extern "C" fn shown(x: i32) -> i32; }
struct A; struct B;
impl Name for A { extern "C" fn shown(x: i32) -> i32 { println!("A {x}"); x + 1 } }
impl Name for B { extern "C" fn shown(x: i32) -> i32 { println!("B {x}"); x * 2 } }
struct Wrap;
impl Wrap {
    #[unsafe(naked)]
    extern "C" fn method(&self, y: u32) -> u32 { naked_asm!("mov eax, esi", "neg eax", "ret") }
}
global_asm!(".data", ".globl counter", "counter: .long {start}", ".text", start = const 40u32 + 1);
unsafe extern "C" { static mut counter: u32; }

fn index(at: &mut u32) -> usize { *at += 1; *at as usize }
fn classify(x: i64) -> &'static str {
    unsafe {
        asm!("test {0}, {0}", "js {1}", "jz {2}", in(reg) x,
            label { return "negative"; },
            label { return "zero"; });
    }
    "positive"
}
fn out_jump(x: u64) -> (u64, bool) {
    let y: u64;
    let mut big = false;
    unsafe { asm!("lea {0}, [{1} * 2]", "cmp {1}, 100", "ja {2}", lateout(reg) y, in(reg) x, label { big = true; }); }
    (y, big)
}
struct Noisy(&'static str);
impl Drop for Noisy { fn drop(&mut self) { println!("drop {}", self.0); } }
fn never(x: i32) -> ! {
    unsafe { asm!("mov edi, {0:e}", "call {1}", in(reg) x, sym leave, options(noreturn)); }
}
extern "C" fn leave(x: i32) -> ! { println!("leaving {x}"); std::process::exit(x - 12) }

fn main() {
    println!("{}", sum3(1, 2, 3));
    println!("{} {}", generic::<A>(5), generic::<B>(6));
    println!("{}", Wrap.method(7) as i32);
    unsafe { asm!("inc dword ptr [rip + {}]", sym counter); let c = counter; println!("{c}"); }
    let mut a = [1u32, 2, 3, 4];
    let mut at = 1;
    unsafe { asm!("shl {:e}, 4", inout(reg) a[index(&mut at)]); }
    println!("{a:?} {at}");
    for x in [-1, 0, 1] { println!("{}", classify(x)); }
    println!("{:?} {:?}", out_jump(5), out_jump(500));
    let x = MaybeUninit::<u32>::new(9);
    let mut y = MaybeUninit::<u32>::uninit();
    unsafe { asm!("lea {:r}, [{:r} + 1]", out(reg) y, in(reg) x); println!("{}", y.assume_init()); }
    let closure = |v: u16| -> u16 { let _n = Noisy("n"); let r; unsafe { asm!("xchg {0:l}, {0:h}", inout(reg_abcd) v => r); } r };
    println!("{:#x}", closure(0x1234));
    let f: f32; let bits: u32;
    unsafe { asm!("movd {}, {:e}", out(xmm_reg) f, in(reg) 0x40490fdbu32, options(pure, nomem, nostack, preserves_flags)); }
    unsafe { asm!("movd {:e}, {}", out(reg) bits, in(xmm_reg) 1.5f32); }
    println!("{f} {bits:#x}");
    let m = i64::MIN; let n: i64;
    unsafe { asm!("movabs {}, {}", out(reg) n, const i64::MIN); }
    println!("{}", m == n);
    let mut total = 0u64;
    for i in 0..10u64 { unsafe { asm!("2:", "add {t}, {i}", "dec {i}", "jns 2b", t = inout(reg) total, i = inout(reg) i => _); } }
    println!("{total}");
    let (p, q): (u32, u32);
    unsafe { asm!("mov {p:e}, 1; mov {q:e}, 2", p = out(reg) p, q = out(reg) q); }
    println!("{p} {q} {}", unsafe { let z: u64; asm!("mov {}, {}", out(reg) z, in(reg) main as fn() as usize as u64); z != 0 });
    unsafe { asm!("nop", "/* {{}} */", options(nomem, nostack)) };
    never(12)
}
