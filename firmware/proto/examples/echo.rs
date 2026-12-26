//! This crate as a filter, so that a test in another language can hold it to the golden files:
//!     cargo run --manifest-path firmware/Cargo.toml -p eyebox-proto --example echo < LINES
//!
//! Each line in is one JSON object, and gives one line out. With `direction`, `seq` and `message`, a golden case's, it is encoded:
//! `{"wire": hex}`, null if it is no frame. With `reader` and `wire`, a stream's, it is read: `{"found": [...]}`.

#[path = "../tests/json/mod.rs"]
mod json;

use serde_json::Value;

fn main() {
    for line in std::io::stdin().lines() {
        let asked: Value = serde_json::from_str(&line.expect("a line of text")).expect("a JSON object on each line");
        let answer = match asked["reader"].as_str() {
            Some(reader) => serde_json::json!({ "found": json::read_stream(&json::unhex(asked["wire"].as_str().expect("wire")), reader) }),
            None => serde_json::json!({ "wire": json::encode(&asked).map(|wire| json::hex(wire.as_bytes())) }),
        };
        println!("{answer}");
    }
}
