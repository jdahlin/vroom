/* What an impl's function gives is known where the trait's says `impl A`: a
   pattern covers it (reference.patterns.refutable). */
trait Foo {
    fn bar(self) -> impl Sized;
}

struct Unit;
struct Truth;

impl Foo for Unit {
    fn bar(self) -> &'static () {
        &()
    }
}

impl Foo for Truth {
    fn bar(self) -> (bool, u8) {
        (true, 3)
    }
}

fn main() {
    let &() = Unit.bar();
    let (_, y) = Truth.bar();
    assert!(y == 3);
    let found = match Truth.bar() {
        (true, n) => n,
        (false, _) => 0,
    };
    assert!(found == 3);
}
