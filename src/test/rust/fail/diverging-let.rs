// a pattern that asks for a type which nothing says
fn pair() {
    let (x, y) = return;
}
fn rest() {
    let (..) = return;
}
fn wildcards() {
    let (_, _) = return;
}
fn named() {
    let x @ (a, _) = return;
}
fn array() {
    let [a] = return;
}
fn assigned() {
    (..) = return;
}
fn assigned_part() {
    let a;
    (a, _) = return;
}
fn main() {}
