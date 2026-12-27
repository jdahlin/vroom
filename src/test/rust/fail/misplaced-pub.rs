// `pub` where it says nothing, and names given twice.
trait Has {
    type Item;
    pub fn public();
}

struct A;

impl Has for A {
    type Item = u8;
    type Item = u16;
    pub fn public() {}
    fn public() {}
}

pub impl A {
    fn twice() {}
    fn twice() {}
}

pub unsafe extern "C" {}

enum E {
    pub A,
    B(pub u32),
    C { pub a: u32 },
}

fn main() {}
