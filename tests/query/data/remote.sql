-- The tables query.remote reads (Y-45, D-246). Loaded once into a database
-- made for the test, by a user who may create a schema:
--     psql -v ON_ERROR_STOP=1 -f remote.sql
DROP SCHEMA IF EXISTS inventory CASCADE;
CREATE SCHEMA inventory;

-- The pilot's registrations (inventory.sql).
CREATE TABLE inventory.registrations(name text COLLATE "C" PRIMARY KEY, port integer);
INSERT INTO inventory.registrations VALUES
    ('same', 443), ('changed', 444), ('unreported', NULL);

-- Text whose order is not that of its bytes, and text whose order is.
CREATE TABLE inventory.labels(label text COLLATE "en-x-icu", plain text COLLATE "C");
INSERT INTO inventory.labels VALUES ('a', 'a'), ('B', 'B'), ('a b', 'a b');

-- A value of each type that is read, and the ends of each.
CREATE TABLE inventory.kinds(
    id bigint, small smallint, yes boolean, ratio double precision, single real,
    padded char(4), short varchar(8) COLLATE "C", raw bytea, "Odd ""name" text);
INSERT INTO inventory.kinds VALUES
    (-9223372036854775808, -32768, true, 0.5, 0.25, 'ab', 'x', '\x0041', 'q'),
    (9223372036854775807, 32767, false, -1e300, -2, 'cd', '', '\x', ''),
    (NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL);

-- What has no value in the tool that keeps all of it.
CREATE TABLE inventory.amounts(id integer, amount numeric, ratio double precision);
INSERT INTO inventory.amounts VALUES (1, 1.10, 'NaN');

-- The same type in the first column, which a scan must not ask for unasked.
CREATE TABLE inventory.spent(amount numeric, id integer);
INSERT INTO inventory.spent VALUES (1.10, 1);

-- A scan that is held.
CREATE VIEW inventory.held AS
    SELECT CASE WHEN pg_sleep(20) IS NULL THEN 0 ELSE 1 END AS n;

-- Two schemas for --document (Q-4, D-317): tables with keys, two of whose names differ
-- in case alone, and what `convert --to sql` made of a document.
DROP SCHEMA IF EXISTS company CASCADE;
CREATE SCHEMA company;
CREATE TABLE company.dept(id integer PRIMARY KEY, name text, open boolean);
CREATE TABLE company.emp(
    id integer PRIMARY KEY, dept integer REFERENCES company.dept, "Dept" double precision);
CREATE TABLE company."Emp"(x text);
INSERT INTO company.dept VALUES (2, 'b', true), (1, 'a', false);
INSERT INTO company.emp VALUES (3, 2, 1.5), (1, 2, -2), (2, 1, '-0.0');
CREATE VIEW company.open AS SELECT id FROM company.dept WHERE open;
DROP SCHEMA IF EXISTS cased CASCADE;
CREATE SCHEMA cased;
CREATE TABLE cased."P"("K" integer, k integer PRIMARY KEY);
CREATE TABLE cased.p("K" integer, k integer PRIMARY KEY);
CREATE TABLE cased.c(id integer PRIMARY KEY, up integer REFERENCES cased.p(k));
INSERT INTO cased."P" VALUES (1, 2);
INSERT INTO cased.p VALUES (2, 1);
INSERT INTO cased.c VALUES (5, 1);
-- A row of a table that inherits is that table's and not its parent's too, and a
-- partitioned table has the rows of its parts.
DROP SCHEMA IF EXISTS heirs CASCADE;
CREATE SCHEMA heirs;
CREATE TABLE heirs.up(id integer);
CREATE TABLE heirs.down(extra text) INHERITS (heirs.up);
CREATE TABLE heirs.parts(id integer) PARTITION BY LIST (id);
CREATE TABLE heirs.part_one PARTITION OF heirs.parts FOR VALUES IN (7);
INSERT INTO heirs.up VALUES (1);
INSERT INTO heirs.down VALUES (2, 'x');
INSERT INTO heirs.parts VALUES (7);
DROP SCHEMA IF EXISTS made CASCADE;
CREATE SCHEMA made;
SET search_path = made;
\ir ../../codec/data/sql-records.postgres.sql
DROP SCHEMA IF EXISTS nodes CASCADE;
CREATE SCHEMA nodes;
SET search_path = nodes;
\ir ../../codec/data/sql-nodes.postgres.sql
-- A row that is written again stands after the others.
UPDATE "sql-nodes" SET value = value WHERE seq < 3;
DROP SCHEMA IF EXISTS copied_made CASCADE;
CREATE SCHEMA copied_made;
SET search_path = copied_made;
\ir ../../codec/data/sql-records.copy.sql
DROP SCHEMA IF EXISTS copied_nodes CASCADE;
CREATE SCHEMA copied_nodes;
SET search_path = copied_nodes;
\ir ../../codec/data/sql-nodes.copy.sql
RESET search_path;
-- What an UPDATE changes (Q-13, D-325).
DROP SCHEMA IF EXISTS changed CASCADE;
CREATE SCHEMA changed;
CREATE TABLE changed.kinds(
    id bigint PRIMARY KEY, small smallint, yes boolean, ratio double precision,
    single real, padded char(4), short varchar(3), "Odd ""name" text,
    amount numeric, port integer CHECK (port < 70000));
INSERT INTO changed.kinds VALUES
    (1, 1, true, 0.5, 0.25, 'ab', 'x', 'q', 1.10, 80),
    (2, -5, false, -1e300, -2, 'cd', '', '', 2, 81),
    (3, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL);
CREATE TABLE changed.pairs(a text, b integer, v text, PRIMARY KEY (b, a));
INSERT INTO changed.pairs VALUES ('x', 1, 'one'), ('y', 1, 'two'), ('x', 2, 'three');
CREATE TABLE changed.plain(a integer);
INSERT INTO changed.plain VALUES (1);
CREATE VIEW changed.seen AS SELECT id, port FROM changed.kinds;
-- What the server alone computes.
CREATE TABLE changed.computed(id integer PRIMARY KEY, a integer,
  b integer GENERATED ALWAYS AS (a * 2) STORED, c integer GENERATED ALWAYS AS IDENTITY);
INSERT INTO changed.computed(id, a) VALUES (1, 1);
CREATE TABLE changed.watched(id integer PRIMARY KEY, v integer);
INSERT INTO changed.watched VALUES (1, 10), (2, 20);
CREATE FUNCTION changed.no_op() RETURNS trigger LANGUAGE plpgsql AS
    'BEGIN IF NEW.v = 99 THEN RETURN NULL; END IF; RETURN NEW; END';
CREATE TRIGGER no_op BEFORE UPDATE ON changed.watched
    FOR EACH ROW EXECUTE FUNCTION changed.no_op();
