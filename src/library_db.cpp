#include "library_db.h"
#include "apps.h"
#include "sqlite3.h"
#include <sys/stat.h>
#include <time.h>

namespace librarydb {
static const char* DB_PATH="/data/AS5/library/as5-library.db";
const char* databasePath(){ return DB_PATH; }
static bool exec(sqlite3* db,const char* sql,std::string& error){ char* msg=nullptr; int rc=sqlite3_exec(db,sql,nullptr,nullptr,&msg); if(rc==SQLITE_OK)return true; error=msg?msg:sqlite3_errmsg(db); sqlite3_free(msg); return false; }
static bool prep(sqlite3* db,const char* sql,sqlite3_stmt** st,std::string& error){ if(sqlite3_prepare_v2(db,sql,-1,st,nullptr)==SQLITE_OK)return true; error=sqlite3_errmsg(db); return false; }
static void txt(sqlite3_stmt* st,int n,const std::string& v){sqlite3_bind_text(st,n,v.c_str(),(int)v.size(),SQLITE_TRANSIENT);}
static bool schema(sqlite3* db,std::string& error){
 if(!exec(db,"PRAGMA foreign_keys=ON;"
 "CREATE TABLE IF NOT EXISTS schema_info(id INTEGER PRIMARY KEY CHECK(id=1),version INTEGER NOT NULL);"
 "INSERT OR IGNORE INTO schema_info VALUES(1,1);"
 "CREATE TABLE IF NOT EXISTS scan_runs(id INTEGER PRIMARY KEY AUTOINCREMENT,scanned_at INTEGER NOT NULL,source TEXT NOT NULL,games_count INTEGER NOT NULL,apps_count INTEGER NOT NULL,hidden_count INTEGER NOT NULL,total_bytes INTEGER NOT NULL);"
 "CREATE TABLE IF NOT EXISTS imported_titles(title_id TEXT PRIMARY KEY,name TEXT NOT NULL DEFAULT '',category TEXT NOT NULL DEFAULT '',app_version TEXT NOT NULL DEFAULT '',metadata_dir TEXT NOT NULL DEFAULT '',content_size INTEGER NOT NULL DEFAULT 0,imported_at INTEGER NOT NULL);"
 "CREATE TABLE IF NOT EXISTS installed_titles(title_id TEXT PRIMARY KEY,name TEXT NOT NULL DEFAULT '',category TEXT NOT NULL DEFAULT '',app_version TEXT NOT NULL DEFAULT '',metadata_dir TEXT NOT NULL DEFAULT '',icon_path TEXT NOT NULL DEFAULT '',background_path TEXT NOT NULL DEFAULT '',size_bytes INTEGER NOT NULL DEFAULT 0,is_game INTEGER NOT NULL,installed_verified INTEGER NOT NULL,first_seen INTEGER NOT NULL,last_seen INTEGER NOT NULL,last_seen_scan_id INTEGER NOT NULL REFERENCES scan_runs(id));"
 "CREATE INDEX IF NOT EXISTS idx_titles_game_name ON installed_titles(is_game,name);"
 "CREATE TABLE IF NOT EXISTS artwork_cache(title_id TEXT PRIMARY KEY REFERENCES installed_titles(title_id) ON DELETE CASCADE,icon_cache_path TEXT NOT NULL DEFAULT '',background_cache_path TEXT NOT NULL DEFAULT '',updated_at INTEGER NOT NULL DEFAULT 0);"
 "PRAGMA user_version=1;",error))return false;
 sqlite3_stmt* st=nullptr; if(!prep(db,"SELECT version FROM schema_info WHERE id=1",&st,error))return false;
 int rc=sqlite3_step(st),v=rc==SQLITE_ROW?sqlite3_column_int(st,0):0; sqlite3_finalize(st);
 if(v!=1){error="Unsupported AS5 library database schema version "+std::to_string(v);return false;} return true;
}
bool initialize(std::string& error){
 mkdir("/data/AS5",0777); mkdir("/data/AS5/library",0777);
 sqlite3* db=nullptr; int rc=sqlite3_open_v2(DB_PATH,&db,SQLITE_OPEN_READWRITE|SQLITE_OPEN_CREATE,nullptr);
 if(rc!=SQLITE_OK){error=db?sqlite3_errmsg(db):"SQLite open failed";if(db)sqlite3_close(db);return false;}
 sqlite3_busy_timeout(db,3000); bool ok=schema(db,error); sqlite3_close(db);
 if(ok)error.clear(); return ok;
}
bool saveScanSnapshot(const ::Library& scan,std::string& error){
 if(!initialize(error))return false;
 sqlite3* db=nullptr; int rc=sqlite3_open_v2(DB_PATH,&db,SQLITE_OPEN_READWRITE|SQLITE_OPEN_CREATE,nullptr);
 if(rc!=SQLITE_OK){error=db?sqlite3_errmsg(db):"SQLite open failed";if(db)sqlite3_close(db);return false;}
 sqlite3_busy_timeout(db,3000);
 if(!schema(db,error)||!exec(db,"BEGIN IMMEDIATE",error)){sqlite3_close(db);return false;}
 sqlite3_stmt* run=nullptr;
 if(!prep(db,"INSERT INTO scan_runs(scanned_at,source,games_count,apps_count,hidden_count,total_bytes) VALUES(?,?,?,?,?,?)",&run,error)){exec(db,"ROLLBACK",error);sqlite3_close(db);return false;}
 sqlite3_int64 now=(sqlite3_int64)time(nullptr);
 sqlite3_bind_int64(run,1,now);txt(run,2,scan.source);sqlite3_bind_int(run,3,(int)scan.games.size());sqlite3_bind_int(run,4,(int)scan.media.size());sqlite3_bind_int(run,5,scan.hidden);sqlite3_bind_int64(run,6,(sqlite3_int64)scan.totalBytes);
 rc=sqlite3_step(run);sqlite3_finalize(run);
 if(rc!=SQLITE_DONE){error=sqlite3_errmsg(db);exec(db,"ROLLBACK",error);sqlite3_close(db);return false;}
 sqlite3_int64 sid=sqlite3_last_insert_rowid(db);
 const char* q="INSERT INTO installed_titles(title_id,name,category,app_version,metadata_dir,icon_path,background_path,size_bytes,is_game,installed_verified,first_seen,last_seen,last_seen_scan_id) VALUES(?,?,?,?,?,?,?,?,?,?,?,?,?) ON CONFLICT(title_id) DO UPDATE SET name=excluded.name,category=excluded.category,app_version=excluded.app_version,metadata_dir=excluded.metadata_dir,icon_path=excluded.icon_path,background_path=excluded.background_path,size_bytes=excluded.size_bytes,is_game=excluded.is_game,installed_verified=excluded.installed_verified,last_seen=excluded.last_seen,last_seen_scan_id=excluded.last_seen_scan_id";
 sqlite3_stmt* st=nullptr;if(!prep(db,q,&st,error)){exec(db,"ROLLBACK",error);sqlite3_close(db);return false;}
 auto put=[&](const AppEntry& a)->bool{
 sqlite3_reset(st);sqlite3_clear_bindings(st);txt(st,1,a.id);txt(st,2,a.name);txt(st,3,a.category);txt(st,4,a.version);txt(st,5,a.metaDir);txt(st,6,a.iconPath);txt(st,7,a.bgPath);
 sqlite3_bind_int64(st,8,(sqlite3_int64)a.sizeBytes);sqlite3_bind_int(st,9,a.game?1:0);sqlite3_bind_int(st,10,a.installedVerified?1:0);sqlite3_bind_int64(st,11,now);sqlite3_bind_int64(st,12,now);sqlite3_bind_int64(st,13,sid);return sqlite3_step(st)==SQLITE_DONE;};
 bool ok=true;for(const auto& a:scan.games)if(!put(a)){ok=false;break;}if(ok)for(const auto& a:scan.media)if(!put(a)){ok=false;break;}sqlite3_finalize(st);
 if(!ok){error=sqlite3_errmsg(db);exec(db,"ROLLBACK",error);sqlite3_close(db);return false;}
 sqlite3_stmt* del=nullptr;if(!prep(db,"DELETE FROM installed_titles WHERE last_seen_scan_id<>?",&del,error)){exec(db,"ROLLBACK",error);sqlite3_close(db);return false;}
 sqlite3_bind_int64(del,1,sid);rc=sqlite3_step(del);sqlite3_finalize(del);
 if(rc!=SQLITE_DONE||!exec(db,"COMMIT",error)){if(error.empty())error=sqlite3_errmsg(db);exec(db,"ROLLBACK",error);sqlite3_close(db);return false;}
 sqlite3_close(db);error.clear();return true;
}
}
