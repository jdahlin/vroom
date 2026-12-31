/* Modules that all `use` each other's names, and their enumerations' too: a
   macro is found however many ways there are, and a crate's name that is none
   of theirs is the crate's. */
/* rust-run-edition: 2021 */
/* rust-run-flags: --extern other=crates/circles.rs */
mod m0 {
    #![allow(unused_imports, dead_code)]
    pub use crate::m1::*;
    pub use crate::m2::*;
    pub use crate::m3::*;
    pub use crate::m4::*;
    pub use crate::m5::*;
    pub use crate::m6::*;
    pub use crate::m7::*;
    pub use crate::m8::*;
    pub use crate::m9::*;
    pub use crate::m10::*;
    pub use crate::m11::*;
    pub use crate::m12::*;
    pub use crate::m13::*;
    pub use self::Kind0::*;
    pub enum Kind0 {
        A0,
    }
}
mod m1 {
    #![allow(unused_imports, dead_code)]
    pub use crate::m0::*;
    pub use crate::m2::*;
    pub use crate::m3::*;
    pub use crate::m4::*;
    pub use crate::m5::*;
    pub use crate::m6::*;
    pub use crate::m7::*;
    pub use crate::m8::*;
    pub use crate::m9::*;
    pub use crate::m10::*;
    pub use crate::m11::*;
    pub use crate::m12::*;
    pub use crate::m13::*;
    pub use self::Kind1::*;
    pub enum Kind1 {
        A1,
    }
}
mod m2 {
    #![allow(unused_imports, dead_code)]
    pub use crate::m0::*;
    pub use crate::m1::*;
    pub use crate::m3::*;
    pub use crate::m4::*;
    pub use crate::m5::*;
    pub use crate::m6::*;
    pub use crate::m7::*;
    pub use crate::m8::*;
    pub use crate::m9::*;
    pub use crate::m10::*;
    pub use crate::m11::*;
    pub use crate::m12::*;
    pub use crate::m13::*;
    pub use self::Kind2::*;
    pub enum Kind2 {
        A2,
    }
}
mod m3 {
    #![allow(unused_imports, dead_code)]
    pub use crate::m0::*;
    pub use crate::m1::*;
    pub use crate::m2::*;
    pub use crate::m4::*;
    pub use crate::m5::*;
    pub use crate::m6::*;
    pub use crate::m7::*;
    pub use crate::m8::*;
    pub use crate::m9::*;
    pub use crate::m10::*;
    pub use crate::m11::*;
    pub use crate::m12::*;
    pub use crate::m13::*;
    pub use self::Kind3::*;
    pub enum Kind3 {
        A3,
    }
}
mod m4 {
    #![allow(unused_imports, dead_code)]
    pub use crate::m0::*;
    pub use crate::m1::*;
    pub use crate::m2::*;
    pub use crate::m3::*;
    pub use crate::m5::*;
    pub use crate::m6::*;
    pub use crate::m7::*;
    pub use crate::m8::*;
    pub use crate::m9::*;
    pub use crate::m10::*;
    pub use crate::m11::*;
    pub use crate::m12::*;
    pub use crate::m13::*;
    pub use self::Kind4::*;
    pub enum Kind4 {
        A4,
    }
}
mod m5 {
    #![allow(unused_imports, dead_code)]
    pub use crate::m0::*;
    pub use crate::m1::*;
    pub use crate::m2::*;
    pub use crate::m3::*;
    pub use crate::m4::*;
    pub use crate::m6::*;
    pub use crate::m7::*;
    pub use crate::m8::*;
    pub use crate::m9::*;
    pub use crate::m10::*;
    pub use crate::m11::*;
    pub use crate::m12::*;
    pub use crate::m13::*;
    pub use self::Kind5::*;
    pub enum Kind5 {
        A5,
    }
}
mod m6 {
    #![allow(unused_imports, dead_code)]
    pub use crate::m0::*;
    pub use crate::m1::*;
    pub use crate::m2::*;
    pub use crate::m3::*;
    pub use crate::m4::*;
    pub use crate::m5::*;
    pub use crate::m7::*;
    pub use crate::m8::*;
    pub use crate::m9::*;
    pub use crate::m10::*;
    pub use crate::m11::*;
    pub use crate::m12::*;
    pub use crate::m13::*;
    pub use self::Kind6::*;
    pub enum Kind6 {
        A6,
    }
}
mod m7 {
    #![allow(unused_imports, dead_code)]
    pub use crate::m0::*;
    pub use crate::m1::*;
    pub use crate::m2::*;
    pub use crate::m3::*;
    pub use crate::m4::*;
    pub use crate::m5::*;
    pub use crate::m6::*;
    pub use crate::m8::*;
    pub use crate::m9::*;
    pub use crate::m10::*;
    pub use crate::m11::*;
    pub use crate::m12::*;
    pub use crate::m13::*;
    pub use self::Kind7::*;
    pub enum Kind7 {
        A7,
    }
}
mod m8 {
    #![allow(unused_imports, dead_code)]
    pub use crate::m0::*;
    pub use crate::m1::*;
    pub use crate::m2::*;
    pub use crate::m3::*;
    pub use crate::m4::*;
    pub use crate::m5::*;
    pub use crate::m6::*;
    pub use crate::m7::*;
    pub use crate::m9::*;
    pub use crate::m10::*;
    pub use crate::m11::*;
    pub use crate::m12::*;
    pub use crate::m13::*;
    pub use self::Kind8::*;
    pub enum Kind8 {
        A8,
    }
}
mod m9 {
    #![allow(unused_imports, dead_code)]
    pub use crate::m0::*;
    pub use crate::m1::*;
    pub use crate::m2::*;
    pub use crate::m3::*;
    pub use crate::m4::*;
    pub use crate::m5::*;
    pub use crate::m6::*;
    pub use crate::m7::*;
    pub use crate::m8::*;
    pub use crate::m10::*;
    pub use crate::m11::*;
    pub use crate::m12::*;
    pub use crate::m13::*;
    pub use self::Kind9::*;
    pub enum Kind9 {
        A9,
    }
}
mod m10 {
    #![allow(unused_imports, dead_code)]
    pub use crate::m0::*;
    pub use crate::m1::*;
    pub use crate::m2::*;
    pub use crate::m3::*;
    pub use crate::m4::*;
    pub use crate::m5::*;
    pub use crate::m6::*;
    pub use crate::m7::*;
    pub use crate::m8::*;
    pub use crate::m9::*;
    pub use crate::m11::*;
    pub use crate::m12::*;
    pub use crate::m13::*;
    pub use self::Kind10::*;
    pub enum Kind10 {
        A10,
    }
}
mod m11 {
    #![allow(unused_imports, dead_code)]
    pub use crate::m0::*;
    pub use crate::m1::*;
    pub use crate::m2::*;
    pub use crate::m3::*;
    pub use crate::m4::*;
    pub use crate::m5::*;
    pub use crate::m6::*;
    pub use crate::m7::*;
    pub use crate::m8::*;
    pub use crate::m9::*;
    pub use crate::m10::*;
    pub use crate::m12::*;
    pub use crate::m13::*;
    pub use self::Kind11::*;
    pub enum Kind11 {
        A11,
    }
}
mod m12 {
    #![allow(unused_imports, dead_code)]
    pub use crate::m0::*;
    pub use crate::m1::*;
    pub use crate::m2::*;
    pub use crate::m3::*;
    pub use crate::m4::*;
    pub use crate::m5::*;
    pub use crate::m6::*;
    pub use crate::m7::*;
    pub use crate::m8::*;
    pub use crate::m9::*;
    pub use crate::m10::*;
    pub use crate::m11::*;
    pub use crate::m13::*;
    pub use self::Kind12::*;
    pub enum Kind12 {
        A12,
    }
}
mod m13 {
    #![allow(unused_imports, dead_code)]
    pub use crate::m0::*;
    pub use crate::m1::*;
    pub use crate::m2::*;
    pub use crate::m3::*;
    pub use crate::m4::*;
    pub use crate::m5::*;
    pub use crate::m6::*;
    pub use crate::m7::*;
    pub use crate::m8::*;
    pub use crate::m9::*;
    pub use crate::m10::*;
    pub use crate::m11::*;
    pub use crate::m12::*;
    pub use self::Kind13::*;
    pub enum Kind13 {
        A13,
    }
    pub use crate::given::named;
    other::one!(one);
    pub fn f() -> u32 {
        let _ = A13;
        one() + named!()
    }
}
mod given {
    macro_rules! named {
        () => {
            2
        };
    }
    pub(crate) use named;
}
fn main() {
    assert!(m13::f() == 3);
}
