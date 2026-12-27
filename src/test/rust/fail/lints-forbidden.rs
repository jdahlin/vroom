/* a lint that is forbidden stays so; of a group, that is only a lint itself */
#![forbid(non_snake_case, unused)]
#![deny(forbidden_lint_groups)]

#[allow(non_snake_case)]
fn One() {}

#[expect(unused_variables)]
fn two() {
    let a = 1;
}

#[deny(non_snake_case)]
fn main() {
    One();
    two();
}
