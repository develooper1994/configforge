-- The tables query.update_db changes (Q-13, D-325).
CREATE TABLE services(
    id INTEGER PRIMARY KEY, name TEXT NOT NULL, port INTEGER CHECK (port < 70000),
    load REAL, note, size NUMERIC(8, 2), raw BLOB);
INSERT INTO services VALUES
    (1, 'web', 80, 0.5, 'front', 10, x'00ff'),
    (2, 'db', 5432, 2.5, NULL, 2.25, NULL),
    (7, 'it''s', NULL, NULL, 3, NULL, x'');
CREATE TABLE pairs(a TEXT, b INTEGER, v TEXT, PRIMARY KEY (b, a)) WITHOUT ROWID;
INSERT INTO pairs VALUES ('x', 1, 'one'), ('y', 1, 'two'), ('x', 2, 'three');
-- No key, and columns that take a row's number's names.
CREATE TABLE plain(rowid TEXT, oid INTEGER);
INSERT INTO plain VALUES ('same', 1), ('same', 1), ('other', 2);
CREATE TABLE hidden(rowid, _rowid_, oid);
CREATE VIEW ports AS SELECT name, port FROM services;
CREATE TABLE log(n INTEGER);
INSERT INTO log VALUES (0);
CREATE TABLE watched(id INTEGER PRIMARY KEY, v INTEGER UNIQUE);
INSERT INTO watched VALUES (1, 10), (2, 20), (3, 30);
CREATE TRIGGER seen AFTER UPDATE ON watched BEGIN UPDATE log SET n = n + 1; END;
CREATE TABLE "odd ""table"("a ""b" INTEGER, "ö" TEXT);
INSERT INTO "odd ""table" VALUES (1, 'x');
CREATE TABLE child(up INTEGER REFERENCES services(id));
INSERT INTO child VALUES (1);
CREATE TABLE tight(k ANY PRIMARY KEY, i INT, a ANY) STRICT, WITHOUT ROWID;
INSERT INTO tight VALUES ('k', 1, '1');
-- Constraints that would take another row away, or another value, without a word.
CREATE TABLE replacing(
    id INTEGER PRIMARY KEY, v TEXT UNIQUE ON CONFLICT REPLACE,
    n INTEGER NOT NULL ON CONFLICT REPLACE DEFAULT 42);
INSERT INTO replacing VALUES (1, 'a', 1), (2, 'b', 2);
-- A key whose rows its column's own collation takes for one, and a trigger that
-- leaves one of them out.
CREATE TABLE folded(k TEXT COLLATE NOCASE, v TEXT, PRIMARY KEY (k COLLATE BINARY))
    WITHOUT ROWID;
INSERT INTO folded VALUES ('A', 'picked'), ('a', 'other');
CREATE TABLE skipping(k TEXT COLLATE NOCASE, v TEXT, PRIMARY KEY (k COLLATE BINARY))
    WITHOUT ROWID;
INSERT INTO skipping VALUES ('A', 'picked'), ('a', 'other');
CREATE TRIGGER skip BEFORE UPDATE ON skipping WHEN old.k = 'A' COLLATE BINARY
    BEGIN SELECT RAISE(IGNORE); END;
-- What the database computes, and rows that change with others.
CREATE TABLE computed(id INTEGER PRIMARY KEY, a INT, b INT GENERATED ALWAYS AS (a * 2));
INSERT INTO computed(id, a) VALUES (1, 1);
CREATE TABLE coded(id INTEGER PRIMARY KEY, code TEXT UNIQUE);
CREATE TABLE follows(code TEXT REFERENCES coded(code) ON UPDATE CASCADE);
INSERT INTO coded VALUES (1, 'x');
INSERT INTO follows VALUES ('x'), ('x');
