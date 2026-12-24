/* What unions are declared with */
mod union_derive {
    #[derive(Debug)]
    union U { a: u32, b: f32 }
    #[derive(PartialEq)]
    union V { a: u32 }
    #[derive(Clone)]
    union W { a: u32 }
    pub fn main() { }
}
mod union_field_not_copy {
    struct S;
    union U { a: S, b: u8 }
    union E { }
    pub fn main() { }
}
fn main() {}
