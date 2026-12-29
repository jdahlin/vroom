/* a bound that says that a type is itself says nothing of it */
trait Foo {
    type Assoc;
}
trait Other {
    type Same;
}
trait Bar {}
fn needs_bar<S: Bar>() {}

fn one<T: Foo<Assoc = <T as Foo>::Assoc>>() {
    needs_bar::<T::Assoc>();
}

fn two<T: Foo<Assoc = <T as Other>::Same> + Other<Same = <T as Foo>::Assoc>>() {
    needs_bar::<T::Assoc>();
}

fn main() {}
