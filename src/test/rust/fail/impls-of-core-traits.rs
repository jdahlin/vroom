/* whose type says something of itself by them: only a type of this crate */
struct L(*const u8);
#[derive(Clone)]
struct D;
impl Drop for D { fn drop(&mut self) {} }
#[derive(Clone)]
struct E;
#[derive(Clone)]
struct S(u8, E);
trait A {}
impl Copy for D {}
impl Copy for S {}
impl Copy for dyn A {}
impl Drop for dyn A { fn drop(&mut self) {} }
unsafe impl Send for dyn A {}
unsafe impl Sync for &L {}
struct G<T>(*const T);
impl<T> Clone for G<T> { fn clone(&self) -> G<T> { *self } }
impl<T> Copy for G<T> {}
fn main() {}
