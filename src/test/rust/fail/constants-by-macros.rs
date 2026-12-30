// A macro's call in a constant argument names what the call becomes: the
// generic type in it is no more allowed there than one that is written out.
macro_rules! size { ($t:ty) => { core::mem::size_of::<$t>() } }
macro_rules! none { ($t:ty) => { 0 } }
struct S<W>(W);
fn f<W>() -> [u8; { size!(W) }] { loop {} }
fn g<W>() -> [u8; { none!(W) }] { [] }
impl<W> S<W> { fn h() -> [u8; { size!(Self) }] { loop {} } }
fn main() { g::<u8>(); }
