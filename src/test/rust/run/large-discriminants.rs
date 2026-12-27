// a discriminant that needs all of a u64
#[repr(u64)]
#[derive(Clone, Copy, PartialEq, Debug)]
enum Mask {
    Low = 0x0000_0000_ffff_ffff,
    High = 0xffff_ffff_0000_0000,
    Top = 1 << 63,
}

fn name(m: Mask) -> &'static str {
    match m {
        Mask::Low => "low",
        Mask::High => "high",
        Mask::Top => "top",
    }
}

fn main() {
    for m in [Mask::Low, Mask::High, Mask::Top] {
        println!("{:?} {} {:x} {}", m, name(m), m as u64, m == Mask::High);
    }
}
