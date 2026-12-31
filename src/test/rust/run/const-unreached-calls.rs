// What is behind a statement that never ends is no part of a constant: it may
// call what is not const (zerocopy's transmute! has the types checked so)

macro_rules! same_size {
    ($e:expr) => {{
        let e = $e;
        if false {
            fn checked<A, B>(from: A) -> B
            where
                A: Copy,
                B: Copy,
            {
                let _ = from;
                loop {}
            }
            loop {}
            #[allow(unreachable_code)]
            checked(e)
        } else {
            unsafe { core::mem::transmute(e) }
        }
    }};
}

const fn bits(f: f32) -> u32 {
    same_size!(f)
}

const ONE: u32 = bits(1.0);

fn main() {
    assert_eq!(ONE, 0x3f80_0000);
    assert_eq!(bits(-2.0), 0xc000_0000);
}
