-- Y-44: one port held as a number, as text and in a column with no type.
CREATE TABLE ports(id INTEGER, as_int INTEGER, as_text TEXT, loose,
                   "two words" TEXT);
INSERT INTO ports VALUES (1, 443, '443', '443', 'it''s');
INSERT INTO ports VALUES (2, 80, '80', 443, NULL);
INSERT INTO ports VALUES (3, NULL, NULL, NULL, NULL);
