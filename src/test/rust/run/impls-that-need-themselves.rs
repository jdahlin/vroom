/* rust-run-needs: newer std */
// what an impl is for may be said by a projection that needs the impl's own
// `where`, or the other impls of the trait
struct D;
struct Unit;
struct Other;
trait Sized2 {}
trait Allocator<N, R, C = Unit> {
    type Buffer;
}
impl<N, R: Sized2, C: Sized2> Allocator<N, R, C> for D {
    type Buffer = (N, R, C);
}
impl<N, C> Allocator<N, Other, C> for D {
    type Buffer = (N, C);
}
type Owned<N, R, C> = <D as Allocator<N, R, C>>::Buffer;
struct Matrix<S>(S);
type VectorN<N, R> = Matrix<Owned<N, R, Unit>>;
struct Point<N, R>(VectorN<N, R>)
where
    D: Allocator<N, R>;
impl<N, R> From<VectorN<N, R>> for Point<N, R>
where
    D: Allocator<N, R>,
{
    fn from(v: VectorN<N, R>) -> Self {
        Point(v)
    }
}

trait HasProvider<T: ?Sized> {
    fn name(&self) -> &'static str;
}
trait Provider<M> {
    type Interface: ?Sized;
}
trait Repository {}
struct Connection;
impl<M> Provider<M> for Connection {
    type Interface = Connection;
}
struct Stored;
impl<M: HasProvider<Connection>> Provider<M> for Stored {
    type Interface = dyn Repository;
}
struct Module;
impl HasProvider<<Connection as Provider<Self>>::Interface> for Module {
    fn name(&self) -> &'static str {
        "connection"
    }
}
impl HasProvider<<Stored as Provider<Self>>::Interface> for Module {
    fn name(&self) -> &'static str {
        "repository"
    }
}

fn main() {
    let p: Point<u8, Other> = Matrix((1u8, Unit)).into();
    println!("{}", p.0.0.0);
    println!("{}", <Module as HasProvider<Connection>>::name(&Module));
    println!("{}", <Module as HasProvider<dyn Repository>>::name(&Module));
}
