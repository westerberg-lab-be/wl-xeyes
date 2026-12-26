//! The wire format against `tests/golden/box-v1/`, which the Python reference makes, and against whatever else comes over a line.

mod json;

use eyebox_proto::*;
use serde_json::Value;

fn golden(name: &str) -> Vec<Value> {
    let path = format!("{}/../../tests/golden/box-v1/{name}.json", env!("CARGO_MANIFEST_DIR"));
    let text = std::fs::read_to_string(&path).unwrap_or_else(|why| panic!("{path}: {why}"));
    let cases: Vec<Value> = serde_json::from_str(&text).unwrap();
    assert!(cases.len() >= 10, "{name}: only {} cases", cases.len());
    cases
}

fn wire(case: &Value) -> Vec<u8> {
    json::unhex(case["wire"].as_str().unwrap())
}

/// A case's frame without the `0x00` that ends it.
fn run(case: &Value) -> Vec<u8> {
    let mut run = wire(case);
    assert_eq!(run.pop(), Some(0), "{}", case["name"]);
    run
}

fn reader(case: &Value) -> &'static str {
    if case["direction"] == "to box" { "box" } else { "tracker" }
}

/// A frame of this body as it stands, with a CRC that fits.
fn sealed(body: &[u8]) -> Vec<u8> {
    let body = [body, &crc16(body).to_le_bytes()].concat();
    let mut run = vec![0; body.len() + body.len() / 254 + 1];
    let length = cobs_encode(&body, &mut run).unwrap();
    run.truncate(length);
    run
}

/// The same numbers in every run of the tests: xorshift, 64 bits.
struct Dice(u64);

impl Dice {
    fn next(&mut self) -> u64 {
        self.0 ^= self.0 << 13;
        self.0 ^= self.0 >> 7;
        self.0 ^= self.0 << 17;
        self.0
    }

    fn below(&mut self, n: usize) -> usize {
        (self.next() % n as u64) as usize
    }

    fn bytes(&mut self, n: usize) -> Vec<u8> {
        (0..n).map(|_| self.next() as u8).collect()
    }
}

// The golden files -----------------------------------------------------------------------------------------------------------------------

#[test]
fn the_line_runs_at_the_contracts_speed() {
    let text = std::fs::read_to_string(concat!(env!("CARGO_MANIFEST_DIR"), "/../../docs/contracts/eye-box.md")).unwrap();
    let baud = text.split_once("1 stop bit, ").unwrap().1.split_once(" baud").unwrap().0;
    assert_eq!(baud.replace(' ', "").parse(), Ok(BOX_BAUD));
}

#[test]
fn golden_cases_round_trip() {
    for case in golden("cases") {
        let made = json::encode(&case).unwrap_or_else(|| panic!("{} is not encoded", case["name"]));
        assert_eq!(json::hex(made.as_bytes()), case["wire"], "{}", case["name"]);
        let read = json::read_run(&run(&case), reader(&case));
        assert_eq!(read, serde_json::json!({ "seq": case["seq"], "message": case["message"] }), "{}", case["name"]);
    }
}

#[test]
fn bad_cases_fail_with_their_error() {
    for case in golden("bad") {
        let bytes = wire(&case);
        // The end that such a frame goes to, as far as it says; where it does not, both ends must name the same fault.
        let mut body = vec![0; bytes.len()];
        let ends = match cobs_decode(&bytes[..bytes.len() - 1], &mut body) {
            Ok(length) if length > 1 => vec![if body[1] & 0x80 == 0 { "box" } else { "tracker" }],
            _ => vec!["box", "tracker"],
        };
        for end in ends {
            // Whole, for whoever has a run from elsewhere, and byte by byte.
            assert_eq!(json::read_run(&bytes[..bytes.len() - 1], end), case["error"], "{} at the {end}", case["name"]);
            assert_eq!(json::read_stream(&bytes, end), [case["error"].clone()], "{} at the {end}", case["name"]);
        }
    }
}

#[test]
fn streams_are_taken_apart() {
    for case in golden("stream") {
        let found = json::read_stream(&wire(&case), case["reader"].as_str().unwrap());
        assert_eq!(Value::from(found), case["found"], "{}", case["name"]);
    }
}

#[test]
fn records_round_trip() {
    for case in golden("records") {
        let word = u32::try_from(case["word"].as_u64().unwrap()).unwrap();
        let fields = &case["fields"];
        let number = |name: &str| fields[name].as_u64().unwrap();
        let bit = |name: &str| [false, true][number(name) as usize];
        let record = RecordWord {
            barcode: bit("barcode"),
            face: bit("face"),
            body: bit("body"),
            left_sent: bit("left_sent"),
            left_exposures: number("left_exposures") as u8,
            left_delay: number("left_delay") as u16,
            right_sent: bit("right_sent"),
            right_exposures: number("right_exposures") as u8,
            right_delay: number("right_delay") as u16,
        };
        assert_eq!(fields.as_object().unwrap().len(), 9);
        assert_eq!(record.pack(), Some(word), "{}", case["name"]);
        assert_eq!(RecordWord::unpack(word), record, "{}", case["name"]);
        assert_eq!(RecordWord::unpack(word | 1 << 31), record, "{}: bit 31 is ignored", case["name"]);
    }
}

#[test]
fn no_frame_holds_a_zero_byte_but_its_delimiter() {
    for case in golden("cases") {
        let made = json::encode(&case).unwrap();
        assert_eq!(made.as_bytes().iter().position(|byte| *byte == 0), Some(made.as_bytes().len() - 1), "{}", case["name"]);
    }
    let mut dice = Dice(1);
    for n in 0..=295 {
        for payload in [vec![0; n], dice.bytes(n), vec![0xFF; n]] {
            let request = Request::Unknown { kind: 0x7F, payload: Payload::new(&payload).unwrap() };
            let made = encode_request(0, &request).unwrap();
            let (end, run) = made.as_bytes().split_last().unwrap();
            assert!(*end == 0 && !run.contains(&0) && run.len() <= MAX_ENCODED, "{n} bytes");
            assert_eq!(decode_request(run), Ok((0, request)));
        }
    }
}

#[test]
fn a_single_bit_flip_in_any_golden_frame_fails() {
    for case in golden("cases") {
        let run = run(&case);
        for bit in 0..8 * run.len() {
            let mut flipped = run.clone();
            flipped[bit / 8] ^= 1 << (bit % 8);
            assert!(json::read_run(&flipped, reader(&case)).is_string(), "{}: bit {bit} taken", case["name"]);
            // Over the line a byte that became 0 makes two runs of it, and none of them is taken either.
            flipped.push(0);
            let found = json::read_stream(&flipped, reader(&case));
            assert!(!found.is_empty() && found.iter().all(Value::is_string), "{}: bit {bit} taken from the line", case["name"]);
        }
    }
}

// The pieces -----------------------------------------------------------------------------------------------------------------------------

#[test]
fn the_crcs_check_value() {
    assert_eq!(crc16(b"123456789"), 0x29B1);
    assert_eq!(crc16(b""), 0xFFFF);
}

#[test]
fn cobs_by_hand() {
    let ones = |n: usize| "01".repeat(n);
    for (data, coded) in [
        ("".into(), "01".into()),
        ("00".into(), "0101".into()),
        ("0000".into(), "010101".into()),
        ("11220033".into(), "0311220233".into()),
        ("11000000".into(), "0211010101".into()),
        (ones(253) + "00", format!("fe{}01", ones(253))),
        (ones(254), format!("ff{}", ones(254))),
        (ones(255), format!("ff{}0201", ones(254))),
        (ones(254) + "00", format!("ff{}0101", ones(254))),
        (format!("00{}", ones(254)), format!("01ff{}", ones(254))),
    ] {
        let (data, coded) = (json::unhex(&data), json::unhex(&coded));
        let mut room = [0xEE; 400];
        assert_eq!(cobs_encode(&data, &mut room), Some(coded.len()));
        assert_eq!(room[..coded.len()], coded);
        assert_eq!(cobs_decode(&coded, &mut room), Ok(data.len()));
        assert_eq!(room[..data.len()], data);
        // In a room that is just large enough, and in every one that is not.
        for short in 0..coded.len() {
            assert_eq!(cobs_encode(&data, &mut vec![0; short]), None);
        }
        assert_eq!(cobs_encode(&data, &mut vec![0; coded.len()]), Some(coded.len()));
        for short in 0..data.len() {
            assert_eq!(cobs_decode(&coded, &mut vec![0; short]), Err(Fault::Long));
        }
        assert_eq!(cobs_decode(&coded, &mut vec![0; data.len()]), Ok(data.len()));
    }
}

#[test]
fn cobs_refuses_a_zero_and_a_group_past_the_end() {
    for run in ["", "00", "0100", "0001", "031100", "03110022", "0311", "ff01", "02"] {
        assert_eq!(cobs_decode(&json::unhex(run), &mut [0; 400]), Err(Fault::Cobs), "{run}");
    }
}

#[test]
fn deframer_recovers_after_garbage() {
    let dark = encode_request(9, &Request::Dark { silence: 0 }).unwrap();
    let mut dice = Dice(2);
    for n in 0..700 {
        let mut bytes = dice.bytes(n);
        bytes.push(0); // what a program that opens the line sends first
        bytes.extend(dark.as_bytes());
        let found = json::read_stream(&bytes, "box");
        let (last, before) = found.split_last().unwrap();
        assert_eq!(*last, serde_json::json!({ "seq": 9, "message": { "kind": "dark", "silence": 0 } }), "after {n} bytes");
        assert!(before.iter().all(Value::is_string));
    }
}

#[test]
fn deframer_drops_an_overlong_run_and_counts_it() {
    let mut deframer = Deframer::new();
    for n in [1, 301, 302, 303, 304, 604, 605, 606, 5000, 302, 1] {
        // An empty run before it is nothing, and what came before leaves nothing behind.
        assert!(deframer.push(0).is_none());
        for _ in 0..n {
            assert!(deframer.push(0x55).is_none());
        }
        match deframer.push(0) {
            Some(Ok(run)) => assert!(n <= MAX_ENCODED && run == vec![0x55; n], "{n}"),
            Some(Err(fault)) => assert!(n > MAX_ENCODED && fault == Fault::Long, "{n}"),
            None => panic!("{n} bytes are not counted"),
        }
    }
}

#[test]
fn a_frame_that_went_the_wrong_way_is_a_fault_of_its_kind() {
    for case in golden("cases") {
        let other = if reader(&case) == "box" { "tracker" } else { "box" };
        assert_eq!(json::read_run(&run(&case), other), "kind", "{}", case["name"]);
    }
    // The contract's order: the kind before the length.
    assert_eq!(decode_request(&sealed(&[1, 0x91, 7])), Err(Fault::Kind));
    assert_eq!(decode_from_box(&sealed(&[1, 0x12, 7])), Err(Fault::Kind));
    assert_eq!(decode_from_box(&sealed(&[1, 0x40, 7])), Err(Fault::Kind));
}

#[test]
fn every_kind_takes_its_own_length_and_no_other() {
    // The payloads' sizes, by the contract's table of requests.
    let sizes = [0, 3, 6, 6, 8, 1, 2, 24, 24, 17, 8, 8, 8, 5, 16, 1, 5];
    assert_eq!(KINDS.len(), sizes.len());
    for ((name, kind), size) in KINDS.iter().zip(sizes) {
        for n in 0..=295 {
            let asked = [&[1, *kind, 7], vec![1; n].as_slice()].concat();
            let read = decode_request(&sealed(&asked));
            assert_eq!(read.is_ok(), n == size, "{name} of {n}");
            assert!(read.is_ok() || read == Err(Fault::Length), "{name} of {n}");
        }
    }
    for n in 0..=295 {
        let answer = |kind: u8| decode_from_box(&sealed(&[&[1, kind, 7], vec![1; n].as_slice()].concat()));
        assert_eq!(answer(0x81).is_ok(), n == 74, "a report of {n}");
        assert_eq!(answer(0x92).is_ok(), n == 1, "a status of {n}");
        assert_eq!(answer(0xC0).is_ok(), n == 26 + 4, "a batch of one in {n}"); // its bytes are all 1, `n` too
        assert_eq!(answer(0x84).is_ok(), n == 1 || n == 26 + 4, "an answer to records of {n}");
    }
}

#[test]
fn every_status_is_known_and_no_other() {
    for number in 0..=255 {
        let read = decode_from_box(&sealed(&[1, 0x92, 7, number]));
        match Status::from_number(number) {
            Some(status) => assert_eq!((number, read), (status as u8, Ok((7, FromBox::Status { kind: kind::LAMP, status })))),
            None => assert_eq!(read, Err(Fault::Status)),
        }
        assert_eq!(Status::from_number(number).is_some(), number <= 8, "{number}");
    }
}

#[test]
fn what_no_end_says_is_not_encoded() {
    let unknown = |kind| encode_request(0, &Request::Unknown { kind, payload: Payload::new(&[]).unwrap() });
    for kind in 0..=255 {
        let known = KINDS.iter().any(|(_, number)| *number == kind);
        assert_eq!(unknown(kind).is_some(), kind < 0x80 && kind != 0x40 && !known, "{kind:#x}");
        for status in Status::ALL {
            let no_answer = kind >= 0x80 || kind == 0x40 || kind == kind::REPORT || (kind, *status) == (kind::RECORDS, Status::Ok);
            assert_eq!(encode_from_box(0, &FromBox::Status { kind, status: *status }).is_none(), no_answer, "{kind:#x} {status:?}");
        }
    }
    assert!(Payload::new(&[1; 295]).is_some() && Payload::new(&[1; 296]).is_none());
    assert!(Records::new(&[]).is_none() && Records::new(&[1]).is_some());
    assert!(Records::new(&[1; 64]).is_some() && Records::new(&[1; 65]).is_none() && Records::new(&[1; 257]).is_none());
}

#[test]
fn a_record_holds_every_value_it_must_and_refuses_the_rest() {
    let off = RecordWord {
        barcode: false,
        face: false,
        body: false,
        left_sent: false,
        left_exposures: 0,
        left_delay: DELAY_NONE,
        right_sent: false,
        right_exposures: 0,
        right_delay: DELAY_NONE,
    };
    for exposures in 0..=5 {
        for delay in 0..=2050 {
            let left = RecordWord { left_sent: true, left_exposures: exposures, left_delay: delay, ..off };
            let right = RecordWord { right_sent: true, right_exposures: exposures, right_delay: delay, ..off };
            let said = if exposures == 0 { delay == 2047 } else { exposures <= 3 && delay <= 2046 };
            for record in [left, right] {
                assert_eq!(record.pack().is_some(), said, "{exposures} exposures, {delay} µs");
                assert!(record.pack().is_none_or(|word| word >> 31 == 0 && RecordWord::unpack(word) == record));
            }
        }
    }
    assert_eq!(RecordWord { body: true, ..off }.pack(), None);
    assert!(RecordWord { body: true, face: true, ..off }.pack().is_some());
}

// Anything at all ------------------------------------------------------------------------------------------------------------------------

/// Everything that reads bytes reads these: nothing panics, and what is taken comes back the same from its own frame.
fn read_all(bytes: &[u8]) -> usize {
    let mut taken = 0;
    let mut reads = |run: &[u8]| {
        for room in [0, 1, run.len() / 2, 302] {
            let _ = cobs_decode(run, &mut vec![0; room]);
        }
        if let Ok((seq, request)) = decode_request(run) {
            let again = encode_request(seq, &request).expect("what was read can be said");
            assert_eq!(decode_request(again.as_bytes().split_last().unwrap().1), Ok((seq, request)));
            taken += 1;
        }
        if let Ok((seq, said)) = decode_from_box(run) {
            let again = encode_from_box(seq, &said).expect("what was read can be said");
            assert_eq!(decode_from_box(again.as_bytes().split_last().unwrap().1), Ok((seq, said)));
            taken += 1;
        }
    };
    reads(bytes);
    let mut deframer = Deframer::new();
    for byte in bytes {
        if let Some(Ok(run)) = deframer.push(*byte) {
            assert!(!run.is_empty() && run.len() <= MAX_ENCODED);
            reads(run);
        }
    }
    taken
}

#[test]
fn no_input_makes_a_reader_panic() {
    let mut dice = Dice(20261225);
    let cases = golden("cases");
    let mut taken = 0;
    for turn in 0..60_000 {
        let n = dice.below(330);
        // Bytes of any kind, or few different ones, so that codes and zeros meet.
        let noise = match turn % 2 {
            0 => dice.bytes(n),
            _ => (0..n).map(|_| [0, 1, 2, 3, 0x55, 0xC0, 0xFE, 0xFF][dice.below(8)]).collect(),
        };
        read_all(&noise);
        for word in noise.chunks_exact(4) {
            let record = RecordWord::unpack(u32::from_le_bytes(word.try_into().unwrap()));
            assert!(record.pack().is_none_or(|packed| RecordWord::unpack(packed) == record));
        }
        // A golden frame with some of it changed, cut out or put in twice.
        let mut mutated = wire(&cases[dice.below(cases.len())]);
        for _ in 0..=dice.below(3) {
            let at = dice.below(mutated.len());
            match dice.below(4) {
                0 => mutated[at] = dice.next() as u8,
                1 => mutated.truncate(at + 1),
                2 => drop(mutated.remove(at)),
                _ => mutated.extend_from_within(at..),
            }
            if mutated.is_empty() {
                mutated.push(0);
            }
        }
        read_all(&mutated);
        // A body with a CRC that fits, so that the readers behind that check are reached.
        let number = [0x01, 0x04, 0x12, 0x40, 0x7F, 0x81, 0x84, 0x92, 0xC0][dice.below(9)];
        let length = [0, 1, 2, 25, 26, 30, 74, 286, 295, 296, dice.below(300)][dice.below(11)];
        let mut body = [vec![1, number, 7], dice.bytes(length)].concat();
        if length > 26 && dice.below(2) == 0 {
            body[3 + 9] = ((length - 26) / 4) as u8; // a batch's `n`
        }
        taken += read_all(&sealed(&body));
    }
    assert!(taken > 5_000, "only {taken} frames were taken: the readers were not reached");
}
