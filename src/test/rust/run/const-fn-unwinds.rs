/* A `const fn` makes values that have destructors and moves them on: that they
   would be dropped if it unwound is no reason to refuse it. */
/* rust-run-needs: newer std */
pub struct Many { a: Option<Box<u8>>, m: std::collections::BTreeMap<u8, String>, v: Vec<String>, at: At }
#[derive(Clone, Copy)] pub struct At(u32, u32);
impl At { pub const fn new(a: u32, b: u32) -> Self { Self(a, b) } }
pub struct List(Vec<String>);
impl List { pub const fn new() -> Self { Self(Vec::new()) } }
pub struct Block { block: List, at: At }
impl Block { pub const fn empty(p: u32) -> Self { Self { block: List::new(), at: At::new(p, p) } } }
impl Many { pub const fn new() -> Self { Self { a: None, m: std::collections::BTreeMap::new(), v: Vec::new(), at: At::new(1, 2) } } }
fn main() { let b = Block::empty(3); let m = Many::new(); println!("{} {} {}", b.at.0 + m.at.1 + b.at.1 + m.at.0, b.block.0.len() + m.m.len() + m.v.len(), m.a.is_none()); }
