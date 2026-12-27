/* rust-run-needs: std */
use core::panic::{RefUnwindSafe, UnwindSafe};

#[derive(Clone, Copy, Hash)]
#[repr(packed)]
struct Transition { byte: u8, next: u32, link: u64 }
#[derive(Hash)]
#[repr(C, packed(2))]
struct Pair(u8, u32);
struct Own;
impl UnwindSafe for Own {}
impl RefUnwindSafe for Own {}
fn safe<T: UnwindSafe + RefUnwindSafe>(_: &T) {}
fn hash_of<T: std::hash::Hash>(t: &T) -> u64 {
    use std::hash::Hasher;
    struct Sum(u64);
    impl Hasher for Sum { fn finish(&self) -> u64 { self.0 } fn write(&mut self, b: &[u8]) { for x in b { self.0 = self.0.wrapping_mul(31) + *x as u64; } } }
    let mut h = Sum(1); t.hash(&mut h); h.finish()
}
fn main() {
    let t = Transition { byte: 3, next: 3000, link: 21 };
    println!("{} {}", hash_of(&t), hash_of(&Pair(1, 2)));
    let many = vec![t; 3];
    println!("{} {}", hash_of(&many[2]) == hash_of(&t), { many[1].link });
    safe(&Own);
    safe(&5);
    let mut pair = Pair(1, 70000);
    let at = std::ptr::addr_of_mut!(pair.1);
    unsafe { at.write_unaligned(at.read_unaligned() + 1); }
    println!("{}", { pair.1 });
}
