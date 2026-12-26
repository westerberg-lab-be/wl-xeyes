//! The golden files' JSON to this crate's types and back, for `tests/golden.rs` and `examples/echo.rs`. Every field is named here once
//! more, by hand, so that two that changed places are found.
#![allow(dead_code)] // each of the two uses a part of it

use eyebox_proto::*;
use serde_json::{Map, Value, json};

/// A field's number, exact: never by way of a floating-point one.
fn number<T: TryFrom<i128>>(message: &Value, field: &str) -> T {
    let given = &message[field];
    let whole = given.as_u64().map(i128::from).or(given.as_i64().map(i128::from));
    let whole = whole.unwrap_or_else(|| panic!("{field} is {given}, no whole number"));
    T::try_from(whole).unwrap_or_else(|_| panic!("{field} {whole} does not fit"))
}

fn text<'a>(message: &'a Value, field: &str) -> &'a str {
    message[field].as_str().unwrap_or_else(|| panic!("no {field} in {message}"))
}

pub fn unhex(hex: &str) -> Vec<u8> {
    assert!(hex.len().is_multiple_of(2), "{hex}");
    (0..hex.len()).step_by(2).map(|at| u8::from_str_radix(&hex[at..at + 2], 16).unwrap()).collect()
}

pub fn hex(bytes: &[u8]) -> String {
    bytes.iter().map(|byte| format!("{byte:02x}")).collect()
}

macro_rules! requests {
    ($($name:literal $variant:ident { $($field:ident),* })*) => {
        pub fn request(message: &Value) -> Request {
            match text(message, "kind") {
                $($name => Request::$variant { $($field: number(message, stringify!($field))),* },)*
                "unknown" => Request::Unknown {
                    kind: number(message, "number"),
                    payload: Payload::new(&unhex(text(message, "payload"))).expect("a payload that fits"),
                },
                other => panic!("no request {other}"),
            }
        }

        pub fn request_message(request: &Request) -> Value {
            match request {
                $(Request::$variant { $($field),* } => json!({ "kind": $name, $(stringify!($field): $field),* }),)*
                Request::Unknown { kind, payload } => json!({ "kind": "unknown", "number": kind, "payload": hex(payload.as_bytes()) }),
            }
        }
    };
}

requests! {
    "report" Report {}
    "train" Train { rate_hz, body_every }
    "eye" Eye { eye, what, at }
    "records" Records { run, first, n }
    "head_fixed" HeadFixed { confirm }
    "dark" Dark { silence }
    "lamp" Lamp { mv }
    "session_open" SessionOpen { session, head, confirm, lamp_mv, lamps, flash_delay_us, flash_us }
    "session_resume" SessionResume { session, head, confirm, lamp_mv, lamps, flash_delay_us, flash_us }
    "session_confirm" SessionConfirm { session, head, confirm }
    "session_close" SessionClose { session }
    "lamp_alive" LampAlive { confirm }
    "no_animal" NoAnimal { confirm }
    "behavior_lamps" BehaviorLamps { lamps, flash_delay_us, flash_us }
    "behavior_return" BehaviorReturn { session, number }
    "relay" Relay { on }
    "move" Move { slide, steps }
}

macro_rules! report {
    ($($field:ident)*) => {
        fn report(message: &Value) -> Report {
            Report { $($field: number(message, stringify!($field))),* }
        }

        fn report_message(report: &Report) -> Value {
            let Report { $($field),* } = report;
            // One by one: json! of so many fields goes past the compiler's limit for macros.
            let mut message = Map::new();
            message.insert("kind".into(), json!("report"));
            $(message.insert(stringify!($field).into(), json!($field));)*
            Value::Object(message)
        }
    };
}

report! {
    fw_major fw_minor fw_patch boot_count reset_cause uptime_ms train_hz body_every run pulse
    left_what left_sent left_exposures left_wrong right_what right_sent right_exposures right_wrong
    setup plate head dark_why lamps_why released setup_left_s session lamp_mv lamps relay barcode_age_ms faults bad_frames
}

fn batch(message: &Value) -> Batch {
    let words: Vec<u32> = message["records"].as_array().unwrap().iter().map(|word| word.as_u64().unwrap().try_into().unwrap()).collect();
    assert_eq!(number::<usize>(message, "n"), words.len());
    Batch {
        boot_count: number(message, "boot_count"),
        run: number(message, "run"),
        first: number(message, "first"),
        left_exposures: number(message, "left_exposures"),
        left_wrong: number(message, "left_wrong"),
        right_exposures: number(message, "right_exposures"),
        right_wrong: number(message, "right_wrong"),
        records: Records::new(&words).expect("1 to 64 records"),
    }
}

fn batch_message(kind: &str, batch: &Batch) -> Value {
    let Batch { boot_count, run, first, left_exposures, left_wrong, right_exposures, right_wrong, records } = batch;
    json!({
        "kind": kind, "boot_count": boot_count, "run": run, "first": first, "n": records.as_words().len(), "left_exposures": left_exposures,
        "left_wrong": left_wrong, "right_exposures": right_exposures, "right_wrong": right_wrong, "records": records.as_words(),
    })
}

pub fn from_box(message: &Value) -> FromBox {
    let name = text(message, "kind");
    if message.get("status").is_some() {
        let said = text(message, "status");
        let kind = match name {
            "unknown" => number(message, "number"),
            _ => KINDS.iter().find(|(known, _)| *known == name).unwrap_or_else(|| panic!("no request {name}")).1,
        };
        let status = Status::ALL.iter().find(|status| status.name() == said).unwrap_or_else(|| panic!("no status {said}"));
        return FromBox::Status { kind, status: *status };
    }
    match name {
        "report" => FromBox::Report(report(message)),
        "records" => FromBox::Records(batch(message)),
        "batch" => FromBox::Batch(batch(message)),
        other => panic!("an answer to {other} is a status"),
    }
}

pub fn from_box_message(said: &FromBox) -> Value {
    match said {
        FromBox::Status { kind, status } => match KINDS.iter().find(|(_, known)| known == kind) {
            Some((name, _)) => json!({ "kind": name, "status": status.name() }),
            None => json!({ "kind": "unknown", "number": kind, "status": status.name() }),
        },
        FromBox::Report(report) => report_message(report),
        FromBox::Records(batch) => batch_message("records", batch),
        FromBox::Batch(batch) => batch_message("batch", batch),
    }
}

/// A golden case's frame.
pub fn encode(case: &Value) -> Option<Wire> {
    let (seq, message) = (number(case, "seq"), &case["message"]);
    match text(case, "direction") {
        "to box" => encode_request(seq, &request(message)),
        "from box" => encode_from_box(seq, &from_box(message)),
        other => panic!("no direction {other}"),
    }
}

/// One run without its `0x00`, as `reader`, "box" or "tracker", reads it: `seq` and `message`, or the word for its fault.
pub fn read_run(run: &[u8], reader: &str) -> Value {
    let read = match reader {
        "box" => decode_request(run).map(|(seq, request)| (seq, request_message(&request))),
        "tracker" => decode_from_box(run).map(|(seq, said)| (seq, from_box_message(&said))),
        other => panic!("no reader {other}"),
    };
    match read {
        Ok((seq, message)) => json!({ "seq": seq, "message": message }),
        Err(fault) => json!(fault.name()),
    }
}

/// What `reader` finds in a run of bytes, as `stream.json` has it.
pub fn read_stream(bytes: &[u8], reader: &str) -> Vec<Value> {
    let mut deframer = Deframer::new();
    let mut found = Vec::new();
    for byte in bytes {
        match deframer.push(*byte) {
            None => {}
            Some(Ok(run)) => found.push(read_run(run, reader)),
            Some(Err(fault)) => found.push(json!(fault.name())),
        }
    }
    found
}
