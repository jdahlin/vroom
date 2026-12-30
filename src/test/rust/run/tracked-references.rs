/* rust-run-needs: newer std */
/* rust-run-edition: 2024 */
/* A #[track_caller] closure behind references, whose call may be in core. */
#![feature(stmt_expr_attributes, closure_track_caller)]
use std::panic::Location;
type L = &'static Location<'static>;
fn p(s: &str, l: L) {
    println!(
        "{s}: {}:{}:{}",
        l.file().rsplit('/').next().unwrap(),
        l.line(),
        l.column()
    );
}
fn by_ref_param<F: Fn() -> L>(f: &F) -> L {
    f()
}
fn by_param<F: Fn() -> L>(f: F) -> L {
    f()
}
fn by_mut<F: FnMut() -> L>(mut f: F) -> L {
    f()
}
fn by_mut_ref<F: FnMut() -> L>(f: &mut F) -> L {
    f()
}
fn by_once<F: FnOnce() -> L>(f: F) -> L {
    f()
}
fn by_dyn(f: &dyn Fn() -> L) -> L {
    f()
}
fn by_ref_ref<F: Fn() -> L>(f: &&F) -> L {
    f()
}
fn by_deref<F: Fn() -> L>(f: &F) -> L {
    (*f)()
}
fn main() {
    let mut f = #[track_caller]
    || Location::caller();
    p("direct", f());
    p("param", by_param(f));
    p("mut", by_mut(f));
    p("once", by_once(f));
    p("ref param", by_ref_param(&f));
    p("mut ref", by_mut_ref(&mut f));
    p("deref", by_deref(&f));
    p("ref ref", by_ref_ref(&&f));
    p("param of ref", by_param(&f));
    p("dyn", by_dyn(&f));
    p("&f()", (&f)());
    p("&&f()", (&&f)());
    p("&mut f()", (&mut f)());
    p("box", Box::new(f)());
}
