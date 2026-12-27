/* rust-run-needs: std */
/* rust-run-flags: --test */
/* the options of a program made with --test, and tests that return a value:
   it runs itself */
use std::process::Command;

fn run(options: &[&str]) -> (String, Option<i32>) {
    let out = Command::new(std::env::current_exe().unwrap()).args(options).output().unwrap();
    let text = String::from_utf8(out.stdout).unwrap() + &String::from_utf8(out.stderr).unwrap();
    /* (rustc's says how long it took) */
    let mut shown = String::new();
    for line in text.lines() {
        shown.push_str(line.split("; finished in").next().unwrap());
        shown.push('\n');
    }
    (shown, out.status.code())
}
fn check(options: &[&str], has: &[&str], code: i32) {
    let (text, ended) = run(options);
    for part in has {
        assert!(text.contains(part), "{:?}: no {:?} in\n{}", options, part, text);
    }
    assert_eq!(ended, Some(code), "{:?}", options);
}

/* (run by `failures` alone) */
mod fails {
    fn twice(x: i32) -> i32 { x * 2 }
    #[test]
    #[ignore]
    fn compares() { println!("out"); eprintln!("err"); assert_eq!(twice(3), 7, "of {}", 3); }
    #[test]
    #[ignore]
    #[should_panic(expected = "range")]
    fn another_panic() { let a = [1, 2]; let _ = a[twice(3) as usize]; }
    #[test]
    #[ignore]
    #[should_panic(expected = "options.rs")]
    fn place_is_no_message() { panic!("no") }
    #[test]
    #[ignore]
    #[should_panic]
    fn no_panic() {}
}

mod part {
    #[test]
    fn good() -> Result<(), String> { println!("printed"); Ok(()) }
    #[test]
    fn good_too() {}
    #[test]
    fn number() -> Result<(), std::num::ParseIntError> {
        let n: i32 = "12".parse()?;
        assert_eq!(n, 12);
        Ok(())
    }
    #[test]
    #[ignore = "it fails"]
    fn bad() -> Result<(), String> { Err("no \"x\"".to_string()) }
    #[test]
    fn thread() { std::thread::spawn(|| println!("t")).join().unwrap(); }
}

#[test]
fn filters() {
    check(&["good"], &["running 2 tests", "2 passed; 0 failed; 0 ignored; 0 measured; 13 filtered out"], 0);
    check(&["part::good", "--exact"], &["running 1 test\ntest part::good ... ok\n"], 0);
    check(&["part", "--skip", "good", "--skip=bad"], &["running 2 tests"], 0);
    check(&["number", "thread", "--test-threads=1"], &["running 2 tests"], 0);
    check(&["nothing"], &["running 0 tests\n\ntest result: ok. 0 passed"], 0);
}
#[test]
fn ignored() {
    check(&["bad"], &["test part::bad ... ignored, it fails\n"], 0);
    check(&["--ignored", "part"], &["running 1 test\n", "test part::bad ... FAILED\n", "Error: \"no \\\"x\\\"\"\n",
        "failures:\n    part::bad\n", "test result: FAILED. 0 passed; 1 failed"], 101);
    check(&["--include-ignored", "part"], &["running 5 tests", "4 passed; 1 failed"], 101);
}
#[test]
fn failures() {
    check(&["--ignored", "fails::"], &["running 4 tests\n", "test fails::another_panic - should panic ... FAILED\n",
        "---- fails::no_panic stdout ----\nnote: test did not panic as expected at ", "0 passed; 4 failed",
        "tests-options.rs:43:8\n",
        "note: panic did not contain expected string\n      panic message: \"index out of bounds: the len is 2 but the index is 6\"\n expected substring: \"range\"\n",
        "      panic message: \"no\"\n expected substring: \"options.rs\"\n",
        "---- fails::compares stdout ----\nout\nerr\n\nthread 'fails::compares'", "assertion `left == right` failed: of 3\n  left: 6\n right: 7\n",
        "\nfailures:\n    fails::another_panic\n    fails::compares\n    fails::no_panic\n    fails::place_is_no_message\n"], 101);
}
#[test]
fn list() {
    check(&["--list"], &["\nfilters: test\nignored: test\nlist: test\n", "\n15 tests, 0 benchmarks\n"], 0);
    check(&["list", "--list", "--format=terse"], &["list: test\n"], 0);
    check(&["bad", "--list", "--format", "json", "-Zunstable-options"],
        &["{ \"type\": \"suite\", \"event\": \"discovery\" }\n",
        "\"event\": \"discovered\", \"name\": \"part::bad\", \"ignore\": true, \"ignore_message\": \"it fails\", \"source_path\": \"",
        "\"tests\": 1, \"benchmarks\": 0, \"total\": 1, \"ignored\": 1 }\n"], 0);
}
#[test]
fn output() {
    check(&["--show-output", "good"], &["\nsuccesses:\n\n---- part::good stdout ----\nprinted\n\n\nsuccesses:\n"], 0);
    check(&["part", "--include-ignored", "--format=json", "-Z", "unstable-options"],
        &["{ \"type\": \"suite\", \"event\": \"started\", \"test_count\": 5 }\n",
        "{ \"type\": \"test\", \"event\": \"started\", \"name\": \"part::good\" }\n",
        "{ \"type\": \"test\", \"name\": \"part::good\", \"event\": \"ok\" }\n",
        "\"event\": \"failed\", \"stdout\": \"Error: \\\"no \\\\\\\"x",
        "\"event\": \"failed\", \"passed\": 4, \"failed\": 1, \"ignored\": 0, \"measured\": 0, \"filtered_out\": 10, \"exec_time\": "], 101);
    check(&["-q", "good"], &["running 2 tests\n..\ntest result: ok."], 0);
}
#[test]
fn refused() {
    check(&["--bad"], &["error: Unrecognized option: 'bad'\n"], 101);
    check(&["--test-threads=0"], &["error: argument for --test-threads must not be 0\n"], 101);
    check(&["--format=json"], &["error: The \"json\" format is only accepted on the nightly compiler"], 101);
    check(&["--format=x"], &["error: argument for --format must be pretty, terse, json or junit (was x)\n"], 101);
    check(&["--skip"], &["error: Argument to option 'skip' missing\n"], 101);
}
