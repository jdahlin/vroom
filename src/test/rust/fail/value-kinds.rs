// Names of what is no value, and methods and fields of others.
struct Named {
    a: u32,
}
enum Choice {
    Of { a: u32 },
}
trait Has {
    fn has(&self);
}
type Alias = Named;
mod inside {}

impl Named {
    fn method(&self) -> u32 {
        self.a
    }
}

fn values() {
    let _ = Named;
    let _ = Named(1);
    let _ = Choice;
    let _ = Has;
    let _ = Alias;
    let _ = inside;
    let _ = u32;
}

fn fields(n: Named) {
    let _ = n.method;
    let _ = Choice::Of { b: 1 };
    let _ = Named { b: 1 };
}

fn pattern(n: Named) {
    match n {
        Choice => {}
    }
    match n {
        inside::Choice => {}
        self::Choice => {}
    }
}

fn after() {
    // (one error: the type is not known because of it)
    let a = missing;
    a.method();
    a.field;
    missing = 1;
    missing += 1;
}

fn main(_: u32) {}
