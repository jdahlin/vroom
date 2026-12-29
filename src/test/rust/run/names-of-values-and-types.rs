/* rust-run-needs: newer std */
/* paths, casts and method calls that say little of what they mean */
use std::mem::offset_of;

struct Unit;
impl Unit {
    fn new() -> Unit {
        /* (a type of that name, no value) */
        type Unit = i32;
        let x: Unit = 3;
        println!("{x}");
        let made: Self = Unit;
        made
    }
}

trait Made {
    fn made(x: u8) -> Self;
}
impl Made for u32 {
    fn made(x: u8) -> u32 {
        x as u32 + 1
    }
}

struct Two {
    v: u8,
    w: u16,
}
impl Two {
    fn all() -> &'static [usize] {
        &[offset_of!(Self, v), offset_of!(Self, w)]
    }
    fn one() -> usize {
        let r = &offset_of!(Self, w);
        *r % 2
    }
}

struct Generic<T>(u8, T);
impl<T> Generic<T> {
    fn at() -> &'static usize {
        &offset_of!(Self, 1)
    }
}

trait Load {
    fn load(self) -> u16;
}
impl Load for *const u16 {
    fn load(self) -> u16 {
        unsafe { *self }
    }
}

struct Newtype(u8);
enum Choice {
    Of(u8),
}

fn main() {
    let _ = Unit::new();
    let x: u32 = <_>::made(3);
    let y: String = <_>::default();
    println!("{x} {y:?}");
    println!("{} {}", Two::all().len(), Two::one());
    println!("{}", *Generic::<u8>::at() < 2);
    let two = Two { v: 1, w: 2 };
    println!("{} {}", two.v, two.w);
    let generic = Generic(1, 2u8);
    println!("{} {}", generic.0, generic.1);
    let mut value = 7u16;
    let p: *mut u16 = &mut value;
    println!("{}", p.load());
    let a = Newtype as *const ();
    let b = Choice::Of as fn(u8) -> Choice;
    let c = Choice::Of as usize;
    let Choice::Of(inner) = b(3);
    println!("{} {inner} {} {}", !a.is_null(), c != 0, Newtype(1).0);
}
