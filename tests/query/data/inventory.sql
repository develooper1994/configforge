-- The pilot's inventory (Y-43, D-246).
CREATE TABLE registrations(name TEXT NOT NULL UNIQUE, port INTEGER);
INSERT INTO registrations(name, port) VALUES ('same', 443);
INSERT INTO registrations(name, port) VALUES ('changed', 444);
INSERT INTO registrations(name, port) VALUES ('unreported', NULL);

-- A real, which a build without CF_WITH_REAL stages all the same.
CREATE TABLE readings(x REAL);
INSERT INTO readings VALUES (1.25);
