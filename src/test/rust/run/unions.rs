/* Unions (reference.items.union) */
use std::mem::size_of;

union Bits {
    float: f32,
    bits: u32,
    bytes: [u8; 4],
}
#[repr(C)]
union Wide<T: Copy> {
    all: T,
    pair: (u8, u8),
    word: u64,
}
#[derive(Clone, Copy)]
union Small {
    a: u8,
    b: i8,
}
impl Bits {
    fn new(x: f32) -> Bits {
        Bits { float: x }
    }
    fn sign(&self) -> bool {
        unsafe { self.bits >> 31 != 0 }
    }
}
struct Tagged {
    is_float: bool,
    of: Bits,
}

fn main() {
    let mut u = Bits { float: 1.0 };
    println!("{:x} {:?}", unsafe { u.bits }, unsafe { u.bytes });
    u.bits = 0x4000_0000;
    println!("{}", unsafe { u.float });
    unsafe {
        u.bytes[3] |= 0x80;
        println!("{} {}", u.float, u.sign());
        let r = &mut u.bits;
        *r = 0;
        println!("{}", u.float);
    }
    println!("{} {}", Bits::new(-0.0).sign(), size_of::<Bits>());
    println!("{} {}", size_of::<Wide<u8>>(), size_of::<Wide<[u64; 3]>>());
    let w = Wide::<u16> { word: 0x0102_0304 };
    println!("{:?} {:x}", unsafe { w.pair }, unsafe { w.all });
    let s = Small { a: 255 };
    let t = s;
    println!("{} {} {}", unsafe { s.b }, unsafe { t.a }, size_of::<Small>());
    let mut g = Tagged { is_float: true, of: Bits { float: 2.5 } };
    if g.is_float {
        println!("{}", unsafe { g.of.float });
    }
    g.of.bits = 7;
    println!("{}", unsafe { g.of.bits });
}
