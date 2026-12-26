BEGIN;
SET LOCAL standard_conforming_strings = on;
SET LOCAL client_encoding = 'UTF8';
CREATE TABLE "_configforge" ("version" INTEGER NOT NULL, "name" TEXT NOT NULL, "shape" TEXT NOT NULL, "parent" TEXT, "path" TEXT NOT NULL, "key" TEXT);
CREATE TABLE "_configforge_columns" ("table" TEXT NOT NULL, "column" TEXT NOT NULL, "path" TEXT NOT NULL, "type" TEXT NOT NULL, "made" INTEGER NOT NULL, "null" TEXT);
INSERT INTO "_configforge" VALUES
(1,'sql-nodes','nodes',NULL,'',NULL);
CREATE TABLE "sql-nodes" ("seq" BIGINT PRIMARY KEY, "path" TEXT NOT NULL, "type" TEXT NOT NULL, "value" TEXT);
COPY "sql-nodes" FROM stdin;
0		table	\N
1	name	string	it's "q"; -- \\
2	"a'b"	table	\N
3	"a'b"."x;y\\u000a"	array	\N
4	"a'b"."x;y\\u000a"[0]	int	1
5	"a'b"."x;y\\u000a"[1]	real	-2.5
6	"a'b"."x;y\\u000a"[2]	real	79.0116619
7	"a'b"."x;y\\u000a"[3]	bool	1
8	"a'b"."x;y\\u000a"[4]	null	\N
9	"a'b"."x;y\\u000a"[5]	string	two\r\nlines {r}
10	none	table	\N
11	no	array	\N
12	big	real	18446744073709551615
13	"\\"--\\""	string	'); DROP TABLE t; --
\.
COMMIT;
