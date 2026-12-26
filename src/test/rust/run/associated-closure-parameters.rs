/* a closure whose parameter is an associated type of a parameter of the function around it: what the impl
   for `FnMut` asks is found before that type is known, and again in each instance */
trait Unit { type Raw; fn raw(self) -> Self::Raw; }
#[derive(Clone, Copy)]
struct Metres(u16);
struct Named(&'static str);
impl Unit for Metres { type Raw = u16; fn raw(self) -> u16 { self.0 } }
impl Unit for Named { type Raw = &'static str; fn raw(self) -> &'static str { self.0 } }

trait Step { type Out; fn step(&mut self) -> Self::Out; }
struct Each<A, F> { given: Option<A>, change: F }
impl<A, B, F: FnMut(A) -> B> Step for Each<A, F> {
    type Out = B;
    fn step(&mut self) -> B {
        let given = self.given.take().expect("asked twice");
        (self.change)(given)
    }
}

fn counted<U: Unit>(of: U) -> (usize, U::Raw) {
    let mut calls = 0;
    let mut each = Each { given: Some(of.raw()), change: |raw: U::Raw| { calls += 1; raw } };
    let raw = each.step();
    (calls, raw)
}

fn main() {
    let (calls, metres) = counted(Metres(340));
    println!("{} {}", calls, metres);
    let (calls, name) = counted(Named("sound"));
    println!("{} {}", calls, name);
}
