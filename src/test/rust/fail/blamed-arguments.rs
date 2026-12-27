// A bound that does not hold is said at the argument that it is about.
trait Named {}
struct Not;
struct Holds<T>(T);

fn two<A, B: Named>(_: A, _: B) {}
fn same<A: Named>(_: A, _: A) {}
fn none<A: Named>() {}
fn wrapped<A>(_: Holds<A>)
where
    Holds<A>: Named,
{
}
fn call(_: impl Fn(u8, u8)) {}
fn no_arguments() {}
fn others(_: u8, _: &str) {}

impl<T> Holds<T> {
    fn give<B: Named>(&self, _: u8, _: B) {}
    fn itself(&self)
    where
        T: Named,
    {
    }
}

fn main() {
    two(
        1,
        Not,
    );
    same(
        Not,
        Not,
    );
    none::<
        Not,
    >();
    wrapped(
        Holds(1),
    );
    call(
        no_arguments,
    );
    call(
        others,
    );
    call(
        |a| (),
    );
    Holds(1)
        .give(
            1,
            Not,
        );
    Holds(1)
        .itself();
}
