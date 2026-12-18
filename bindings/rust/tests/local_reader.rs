use configforge::{Builder, Live, LocalReader, Mode};

struct Worker {
    reader: LocalReader,
}

#[test]
fn worker_can_store_a_local_reader() {
    let live = Live::open(Mode::Manual, || {
        Builder::new().define_int("server.port", 8080, 1, 65535, 0)
    })
    .unwrap();
    let mut worker = Worker {
        reader: live.local_reader().unwrap(),
    };
    assert_eq!(worker.reader.get().int("server.port", 0), 8080);
}
