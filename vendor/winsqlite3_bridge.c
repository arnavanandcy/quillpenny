#ifdef _WIN32
#include <windows.h>
#include "sqlite3.h"
#include <stdio.h>
static HMODULE dll;
static FARPROC sym(const char *name){if(!dll)dll=LoadLibraryA("winsqlite3.dll");return dll?GetProcAddress(dll,name):NULL;}
#define RESOLVE(ret,name,args,call,fail) ret name args {typedef ret (__cdecl *fn) args;fn f=(fn)sym(#name);if(!f)return fail;return f call;}
RESOLVE(int,sqlite3_open,(const char *a,sqlite3 **b),(a,b),SQLITE_CANTOPEN)
RESOLVE(int,sqlite3_close,(sqlite3 *a),(a),SQLITE_ERROR)
RESOLVE(int,sqlite3_busy_timeout,(sqlite3 *a,int b),(a,b),SQLITE_ERROR)
RESOLVE(int,sqlite3_exec,(sqlite3 *a,const char *b,int(*c)(void*,int,char**,char**),void*d,char**e),(a,b,c,d,e),SQLITE_ERROR)
RESOLVE(int,sqlite3_prepare_v2,(sqlite3*a,const char*b,int c,sqlite3_stmt**d,const char**e),(a,b,c,d,e),SQLITE_ERROR)
RESOLVE(int,sqlite3_bind_text,(sqlite3_stmt*a,int b,const char*c,int d,void(*e)(void*)),(a,b,c,d,e),SQLITE_ERROR)
RESOLVE(int,sqlite3_bind_int64,(sqlite3_stmt*a,int b,sqlite3_int64 c),(a,b,c),SQLITE_ERROR)
RESOLVE(int,sqlite3_step,(sqlite3_stmt*a),(a),SQLITE_ERROR)
RESOLVE(int,sqlite3_reset,(sqlite3_stmt*a),(a),SQLITE_ERROR)
RESOLVE(int,sqlite3_clear_bindings,(sqlite3_stmt*a),(a),SQLITE_ERROR)
RESOLVE(int,sqlite3_finalize,(sqlite3_stmt*a),(a),SQLITE_ERROR)
RESOLVE(int,sqlite3_changes,(sqlite3*a),(a),0)
RESOLVE(int,sqlite3_column_int,(sqlite3_stmt*a,int b),(a,b),0)
RESOLVE(sqlite3_int64,sqlite3_column_int64,(sqlite3_stmt*a,int b),(a,b),0)
RESOLVE(const unsigned char*,sqlite3_column_text,(sqlite3_stmt*a,int b),(a,b),NULL)
void sqlite3_free(void*a){typedef void (__cdecl *fn)(void*);fn f=(fn)sym("sqlite3_free");if(f)f(a);}
RESOLVE(int,sqlite3_bind_int,(sqlite3_stmt*a,int b,int c),(a,b,c),SQLITE_ERROR)
RESOLVE(int,sqlite3_bind_null,(sqlite3_stmt*a,int b),(a,b),SQLITE_ERROR)
RESOLVE(const char*,sqlite3_errmsg,(sqlite3 *a),(a),"winsqlite3.dll is unavailable")
RESOLVE(sqlite3_int64,sqlite3_last_insert_rowid,(sqlite3 *a),(a),0)
#endif
