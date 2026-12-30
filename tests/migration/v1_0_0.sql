-- Migration fixture "v1_0_0": a database as written by that release (synthetic data only).
CREATE TABLE budgets(id INTEGER PRIMARY KEY,month TEXT NOT NULL,category TEXT NOT NULL,limit_minor INTEGER NOT NULL,UNIQUE(month,category));
INSERT INTO "budgets" VALUES(1,'2026-10','Food',400000);
CREATE TABLE categories(id INTEGER PRIMARY KEY,name TEXT UNIQUE NOT NULL);
INSERT INTO "categories" VALUES(1,'Food');
INSERT INTO "categories" VALUES(2,'Travel');
INSERT INTO "categories" VALUES(3,'Shopping');
INSERT INTO "categories" VALUES(4,'Bills');
INSERT INTO "categories" VALUES(5,'Entertainment');
INSERT INTO "categories" VALUES(6,'Education');
INSERT INTO "categories" VALUES(7,'Health');
INSERT INTO "categories" VALUES(8,'Other');
CREATE TABLE import_actions(id INTEGER PRIMARY KEY,batch_id INTEGER NOT NULL,action TEXT NOT NULL,affected INTEGER NOT NULL,created_at TEXT DEFAULT CURRENT_TIMESTAMP);
CREATE TABLE import_batches(id INTEGER PRIMARY KEY,source TEXT NOT NULL,created_at TEXT DEFAULT CURRENT_TIMESTAMP,imported INTEGER NOT NULL DEFAULT 0,pending INTEGER NOT NULL DEFAULT 0,duplicates INTEGER NOT NULL DEFAULT 0, provider TEXT, doc_hash TEXT, filename TEXT, job_id INTEGER, detected INTEGER NOT NULL DEFAULT 0, invalid INTEGER NOT NULL DEFAULT 0, recon_status TEXT, recon_notes TEXT);
INSERT INTO "import_batches" VALUES(1,'generic','2026-12-30 12:36:19',1,1,0,'generic','81393dcecef92dccc279b8c1aba8696c0a6fafaa758fc2758a025413ca3db98b954db112b160c27f02c17886a24aa6a9bc794b6f4c75af32b23d2edce34090bc','synthetic.txt',1,2,0,'unverified','No opening/closing balances, totals or running balances were found to verify against. ');
CREATE TABLE import_direction(transaction_id INTEGER PRIMARY KEY REFERENCES transactions(id) ON DELETE CASCADE,direction TEXT NOT NULL CHECK(direction IN ('incoming','outgoing')),origin TEXT NOT NULL DEFAULT 'google_pay');
INSERT INTO "import_direction" VALUES(4,'outgoing','generic');
CREATE TABLE import_exceptions(id INTEGER PRIMARY KEY,batch_id INTEGER NOT NULL REFERENCES import_batches(id),external_id TEXT NOT NULL,date TEXT NOT NULL,description TEXT NOT NULL,amount_minor INTEGER NOT NULL,kind TEXT NOT NULL,category TEXT NOT NULL,source_page INTEGER NOT NULL,reason TEXT NOT NULL,state TEXT NOT NULL DEFAULT 'pending', direction TEXT, confidence TEXT, ref TEXT, balance_minor INTEGER, span_hash TEXT, ai_category INTEGER NOT NULL DEFAULT 0,UNIQUE(external_id));
INSERT INTO "import_exceptions" VALUES(1,1,'generic:fp:ec2be8e7e52f8f03:1','2026-11-05','Example Person',1100,'unknown','Other',1,'Direction could not be determined','pending',NULL,'low','',NULL,'efcf32f9eb87a129',0);
CREATE TABLE import_jobs(id INTEGER PRIMARY KEY,state TEXT NOT NULL,phase TEXT NOT NULL DEFAULT '',message TEXT NOT NULL DEFAULT '',filename TEXT NOT NULL DEFAULT '',file_type TEXT NOT NULL DEFAULT '',doc_hash TEXT NOT NULL DEFAULT '',provider TEXT NOT NULL DEFAULT '',use_ai INTEGER NOT NULL DEFAULT 1,pages_done INTEGER NOT NULL DEFAULT 0,pages_total INTEGER NOT NULL DEFAULT 0,candidates INTEGER NOT NULL DEFAULT 0,ai_done INTEGER NOT NULL DEFAULT 0,ai_total INTEGER NOT NULL DEFAULT 0,error_code TEXT NOT NULL DEFAULT '',warnings TEXT NOT NULL DEFAULT '',batch_id INTEGER,result TEXT NOT NULL DEFAULT '',cancel_requested INTEGER NOT NULL DEFAULT 0,attempts INTEGER NOT NULL DEFAULT 0,stage_path TEXT NOT NULL DEFAULT '',created_at TEXT DEFAULT CURRENT_TIMESTAMP,started_at INTEGER NOT NULL DEFAULT 0,updated_at INTEGER NOT NULL DEFAULT 0);
INSERT INTO "import_jobs" VALUES(1,'completed','done','Import complete: 1 saved, 1 held for review, 0 already present.','synthetic.txt','txt','81393dcecef92dccc279b8c1aba8696c0a6fafaa758fc2758a025413ca3db98b954db112b160c27f02c17886a24aa6a9bc794b6f4c75af32b23d2edce34090bc','generic',0,1,1,2,0,0,'','AI assistance was turned off: held records keep category Other.',1,'{"batch_id":1,"detected":2,"imported":1,"pending":1,"duplicates":0,"invalid":0,"provider":"generic","route":"generic parser","recon":"unverified","recon_notes":"No opening/closing balances, totals or running balances were found to verify against. ","pages":1,"gross_in":0,"gross_out":2000,"ai_categorized":0}',0,1,'','2026-12-30 12:36:19',1798634179,1798634179);
CREATE TABLE import_links(transaction_id INTEGER UNIQUE NOT NULL REFERENCES transactions(id) ON DELETE CASCADE,batch_id INTEGER NOT NULL REFERENCES import_batches(id),provider TEXT NOT NULL,external_id TEXT NOT NULL,original_date TEXT NOT NULL,original_amount INTEGER NOT NULL,original_description TEXT NOT NULL,original_type TEXT NOT NULL,original_category TEXT NOT NULL, source_page INTEGER, confidence TEXT, span_hash TEXT, ref TEXT,UNIQUE(provider,external_id));
INSERT INTO "import_links" VALUES(4,1,'generic','generic:fp:484c1f42d93fab48:1','2026-11-06',2000,'Paid to Example Shop','expense','Other',1,'high','6971a3ad56c2e650','');
CREATE TABLE profile(id INTEGER PRIMARY KEY CHECK(id=1),nickname TEXT NOT NULL,currency TEXT NOT NULL DEFAULT 'INR');
INSERT INTO "profile" VALUES(1,'Fixture','INR');
CREATE TABLE reports(id INTEGER PRIMARY KEY,period TEXT,body TEXT,created_at TEXT DEFAULT CURRENT_TIMESTAMP);
INSERT INTO "reports" VALUES(1,'All time','FINANCIAL SNAPSHOT (DETERMINISTIC C REPORT)

Total recorded income: INR 50000.00
Total recorded expenses: INR 812.50
Refunds: INR 99.99
Net cash flow: INR 49287.49

These values were calculated directly from SQLite records by the C engine. Transfers are excluded from income and expense totals. This is not a generative AI report.','2026-12-30 12:36:19');
CREATE TABLE rules(id INTEGER PRIMARY KEY,keyword TEXT NOT NULL,category TEXT NOT NULL);
INSERT INTO "rules" VALUES(1,'EXAMPLE CAFE','Food');
CREATE TABLE transactions(id INTEGER PRIMARY KEY, date TEXT NOT NULL,description TEXT NOT NULL,type TEXT NOT NULL,amount_minor INTEGER NOT NULL,category TEXT NOT NULL DEFAULT 'Other',notes TEXT NOT NULL DEFAULT '',source TEXT NOT NULL DEFAULT 'manual',created_at TEXT DEFAULT CURRENT_TIMESTAMP);
INSERT INTO "transactions" VALUES(1,'2026-10-01','Example salary','income',5000000,'Other','synthetic','manual','2026-12-30 12:36:19');
INSERT INTO "transactions" VALUES(2,'2026-10-03','Example groceries','expense',81250,'Food','synthetic','manual','2026-12-30 12:36:19');
INSERT INTO "transactions" VALUES(3,'2026-11-04','Example refund','refund',9999,'Shopping','synthetic','manual','2026-12-30 12:36:19');
INSERT INTO "transactions" VALUES(4,'2026-11-06','Paid to Example Shop','expense',2000,'Other','Imported statement','pdf','2026-12-30 12:36:19');
CREATE INDEX idx_tx_date ON transactions(date);
CREATE INDEX idx_tx_category ON transactions(category);
CREATE INDEX idx_exc_state ON import_exceptions(state,batch_id);
PRAGMA user_version=2;
