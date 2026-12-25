/* rust-run-needs: core */
/* what `let (u, b);` declares, given values later, is dropped once, and a pattern
   on a struct whose last field has no size finds that field.  Either crashed */
struct D(&'static str); impl Drop for D { fn drop(&mut self) { println!("drop {}", self.0); } }
fn late() { let (s, t) = (D("s"), D("t")); let (u, b); u = D("u"); b = [&t, &s]; println!("{} {}", u.0, b[0].0); let x; x = D("x"); }
struct Foo<T: ?Sized> { a: u16, b: T }
trait Bar { fn get(&self) -> usize; }
impl Bar for usize { fn get(&self) -> usize { *self } }
struct HasDrop<T: ?Sized> { ptr: Box<usize>, data: T }
struct Baz<T: ?Sized> { a: T }
fn main() {
    late();
    let f : Foo<Foo<usize>> = Foo { a: 0, b: Foo { a: 1, b: 17 }};
    let f : &Foo<Foo<dyn Bar>> = &f;
    println!("{}", f.b.b.get());
    let f : Foo<usize> = Foo { a: 0, b: 11 };
    let f : &Foo<dyn Bar> = &f;
    let &Foo { a: _, b: ref bar } = f;
    println!("{}", bar.get());
    let d : HasDrop<Baz<[i32; 4]>> = HasDrop { ptr: Box::new(0), data: Baz { a: [1,2,3,4] } };
    let d : &HasDrop<Baz<[i32]>> = &d;
    println!("{:?}", &d.data.a);
}
