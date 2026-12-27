BEGIN;
SET LOCAL standard_conforming_strings = on;
SET LOCAL client_encoding = 'UTF8';
CREATE TABLE "_configforge" ("version" INTEGER NOT NULL, "name" TEXT NOT NULL, "shape" TEXT NOT NULL, "parent" TEXT, "path" TEXT NOT NULL, "key" TEXT);
CREATE TABLE "_configforge_columns" ("table" TEXT NOT NULL, "column" TEXT NOT NULL, "path" TEXT NOT NULL, "type" TEXT NOT NULL, "made" INTEGER NOT NULL, "null" TEXT);
INSERT INTO "_configforge" VALUES
(1,'people','records',NULL,'people','id'),
(1,'orders','records',NULL,'orders','no'),
(1,'orders.tags','records','orders','tags','_id'),
(1,'orders.items','records','orders','items','_id'),
(1,'orders.items.parts','records','orders.items','parts','_id'),
(1,'colours','records',NULL,'colours','_id');
INSERT INTO "_configforge_columns" VALUES
('people','_pos','','int',1,NULL),
('people','id','id','int',0,NULL),
('people','name','name','string',0,NULL),
('people','address.city','address.city','string',0,NULL),
('people','address.zip','address.zip','string',0,'null'),
('people','boss','boss','int',0,'absent'),
('orders','_pos','','int',1,NULL),
('orders','no','no','string',0,NULL),
('orders','buyer','buyer','int',0,NULL),
('orders','paid','paid','bool',0,NULL),
('orders.tags','_id','','int',1,NULL),
('orders.tags','_parent','','string',1,'empty'),
('orders.tags','_pos','','int',1,NULL),
('orders.tags','value','','string',0,NULL),
('orders.items','_id','','int',1,NULL),
('orders.items','_parent','','string',1,NULL),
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
CREATE TABLE "people" ("_pos" BIGINT NOT NULL, "id" BIGINT NOT NULL PRIMARY KEY, "name" TEXT, "address.city" TEXT, "address.zip" TEXT, "boss" BIGINT);
CREATE TABLE "orders" ("_pos" BIGINT NOT NULL, "no" TEXT NOT NULL PRIMARY KEY, "buyer" BIGINT, "paid" BOOLEAN);
CREATE TABLE "orders.tags" ("_id" BIGINT PRIMARY KEY, "_parent" TEXT NOT NULL REFERENCES "orders" ("no"), "_pos" BIGINT NOT NULL, "value" TEXT, UNIQUE ("_parent", "_pos"));
CREATE TABLE "orders.items" ("_id" BIGINT PRIMARY KEY, "_parent" TEXT NOT NULL REFERENCES "orders" ("no"), "_pos" BIGINT NOT NULL, "sku" TEXT, "n" BIGINT, "price" DOUBLE PRECISION, UNIQUE ("_parent", "_pos"));
CREATE TABLE "orders.items.parts" ("_id" BIGINT PRIMARY KEY, "_parent" BIGINT NOT NULL REFERENCES "orders.items" ("_id"), "_pos" BIGINT NOT NULL, "p" TEXT, UNIQUE ("_parent", "_pos"));
CREATE TABLE "colours" ("_id" BIGINT PRIMARY KEY, "_pos" BIGINT NOT NULL, """a.b""" TEXT);
ALTER TABLE "orders" ADD FOREIGN KEY ("buyer") REFERENCES "people" ("id") DEFERRABLE INITIALLY DEFERRED;
ALTER TABLE "people" ADD FOREIGN KEY ("boss") REFERENCES "people" ("id") DEFERRABLE INITIALLY DEFERRED;
INSERT INTO "people" VALUES
(0,7,'Ada','Ankara','06',NULL),
(1,9,'Can','İzmir',NULL,7);
INSERT INTO "orders" VALUES
(0,'A1',9,TRUE),
(1,'A2',7,FALSE);
INSERT INTO "orders.tags" VALUES
(1,'A1',0,'new'),
(2,'A1',1,'it''s');
INSERT INTO "orders.items" VALUES
(1,'A1',0,'x',2,1.5),
(2,'A1',1,'y',1,79.0116619),
(3,'A2',0,'x',1,'0.0'::float8);
INSERT INTO "orders.items.parts" VALUES
(1,1,0,'lid'),
(2,1,1,'box');
INSERT INTO "colours" VALUES
(1,0,'red'),
(2,1,'blue');
COMMIT;
