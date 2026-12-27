#![deny(unused_must_use, path_statements)]

#[must_use]
struct Ticket;
#[must_use]
trait Task {}
impl Task for u8 {}
#[must_use]
fn answer() -> i32 {
    42
}
fn ticket() -> Ticket {
    Ticket
}
fn task() -> impl Task {
    1u8
}
fn many() -> [(u8, Ticket); 2] {
    [(1, Ticket), (2, Ticket)]
}
fn none() -> [Ticket; 0] {
    []
}

fn main() {
    answer();
    ticket();
    task();
    many();
    none();
    (1, Ticket);
    let a = 1;
    a;
    a == 2;
    a + 1;
    !a;
    &a;
    a > 1 && a < 3;
    || a;
    { ticket() };
    let _ = ticket();
    main();
}
