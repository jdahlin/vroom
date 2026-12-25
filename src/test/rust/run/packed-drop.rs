/* every value that is dropped where it is in a packed type is aligned: its
   destructor prints where it runs, modulo 8 */
struct L(u64);
impl Drop for L { fn drop(&mut self) { println!("drop {} {}", self.0, &raw const self.0 as usize % 8); } }
#[repr(C, packed)] struct P { a: u8, x: L }
struct I { x: L, y: L }
#[repr(C, packed)] struct Q { a: u8, i: I, arr: [L; 2], o: Option<L> }
#[repr(C, packed)] struct N { b: u8, inner: P }
fn set(r: &mut P) { r.x = L(3); }
fn main() {
    let mut p = P { a: 1, x: L(1) }; p.x = L(2); set(&mut p);
    let mut v = [P { a: 1, x: L(10) }, P { a: 1, x: L(11) }]; v[0].x = L(12); let i = 1; v[i].x = L(13);
    let mut q = Q { a: 1, i: I { x: L(20), y: L(21) }, arr: [L(22), L(23)], o: Some(L(24)) };
    q.i.x = L(25); q.arr[1] = L(26); q.arr[i] = L(27); q.o = None; q.i = I { x: L(28), y: L(29) };
    let mut n = N { b: 1, inner: P { a: 1, x: L(30) } }; n.inner.x = L(31);
    println!("partial");
    let k = q.i.x; println!("k {}", k.0);
    let m = N { b: 1, inner: P { a: 1, x: L(40) } }; let z = m.inner.x; println!("z"); drop(z);
    let mut w = Q { a: 1, i: I { x: L(50), y: L(51) }, arr: [L(52), L(53)], o: Some(L(54)) };
    let g = w.i.x; w.i.x = L(55);  println!("end");
}
