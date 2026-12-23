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
