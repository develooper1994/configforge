BEGIN;
SET LOCAL standard_conforming_strings = on;
SET LOCAL client_encoding = 'UTF8';
CREATE TABLE "_configforge" ("version" INTEGER NOT NULL, "name" TEXT NOT NULL, "shape" TEXT NOT NULL, "parent" TEXT, "path" TEXT NOT NULL, "key" TEXT);
CREATE TABLE "_configforge_columns" ("table" TEXT NOT NULL, "column" TEXT NOT NULL, "path" TEXT NOT NULL, "type" TEXT NOT NULL, "made" INTEGER NOT NULL, "null" TEXT);
INSERT INTO "_configforge" VALUES
(1,'people','records',NULL,'people','_id'),
(1,'orders','records',NULL,'orders','_id'),
(1,'orders.tags','records','orders','tags','_id'),
(1,'orders.items','records','orders','items','_id'),
(1,'orders.items.parts','records','orders.items','parts','_id'),
(1,'colours','records',NULL,'colours','_id');
INSERT INTO "_configforge_columns" VALUES
('people','_id','','int',1,NULL),
('people','_pos','','int',1,NULL),
('people','id','id','int',0,NULL),
('people','name','name','string',0,NULL),
('people','address.city','address.city','string',0,NULL),
('people','address.zip','address.zip','string',0,'null'),
('people','boss','boss','int',0,'absent'),
('orders','_id','','int',1,NULL),
('orders','_pos','','int',1,NULL),
('orders','no','no','string',0,NULL),
('orders','buyer','buyer','int',0,NULL),
('orders','paid','paid','bool',0,NULL),
('orders.tags','_id','','int',1,NULL),
('orders.tags','_parent','','int',1,'empty'),
('orders.tags','_pos','','int',1,NULL),
('orders.tags','value','','string',0,NULL),
('orders.items','_id','','int',1,NULL),
('orders.items','_parent','','int',1,NULL),
('orders.items','_pos','','int',1,NULL),
('orders.items','sku','sku','string',0,NULL),
('orders.items','n','n','int',0,NULL),
('orders.items','price','price','real',0,NULL),
('orders.items.parts','_id','','int',1,NULL),
('orders.items.parts','_parent','','int',1,'absent'),
('orders.items.parts','_pos','','int',1,NULL),
('orders.items.parts','p','p','string',0,NULL),
('colours','_id','','int',1,NULL),
('colours','_pos','','int',1,NULL),
('colours','"a.b"','"a.b"','string',0,NULL);
CREATE TABLE "people" ("_id" BIGINT PRIMARY KEY, "_pos" BIGINT NOT NULL, "id" BIGINT, "name" TEXT, "address.city" TEXT, "address.zip" TEXT, "boss" BIGINT);
CREATE TABLE "orders" ("_id" BIGINT PRIMARY KEY, "_pos" BIGINT NOT NULL, "no" TEXT, "buyer" BIGINT, "paid" BOOLEAN);
CREATE TABLE "orders.tags" ("_id" BIGINT PRIMARY KEY, "_parent" BIGINT NOT NULL REFERENCES "orders" ("_id"), "_pos" BIGINT NOT NULL, "value" TEXT, UNIQUE ("_parent", "_pos"));
CREATE TABLE "orders.items" ("_id" BIGINT PRIMARY KEY, "_parent" BIGINT NOT NULL REFERENCES "orders" ("_id"), "_pos" BIGINT NOT NULL, "sku" TEXT, "n" BIGINT, "price" DOUBLE PRECISION, UNIQUE ("_parent", "_pos"));
CREATE TABLE "orders.items.parts" ("_id" BIGINT PRIMARY KEY, "_parent" BIGINT NOT NULL REFERENCES "orders.items" ("_id"), "_pos" BIGINT NOT NULL, "p" TEXT, UNIQUE ("_parent", "_pos"));
CREATE TABLE "colours" ("_id" BIGINT PRIMARY KEY, "_pos" BIGINT NOT NULL, """a.b""" TEXT);
COPY "people" FROM stdin;
1	0	7	Ada	Ankara	06	\N
2	1	9	Can	İzmir	\N	7
\.
COPY "orders" FROM stdin;
1	0	A1	9	TRUE
2	1	A2	7	FALSE
\.
COPY "orders.tags" FROM stdin;
1	1	0	new
2	1	1	it's
\.
COPY "orders.items" FROM stdin;
1	1	0	x	2	1.5
2	1	1	y	1	79.0116619
3	2	0	x	1	0.0
\.
COPY "orders.items.parts" FROM stdin;
1	1	0	lid
2	1	1	box
\.
COPY "colours" FROM stdin;
1	0	red
2	1	blue
\.
COMMIT;
