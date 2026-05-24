#ifndef OTSL_DB_SCHEMA_H
#define OTSL_DB_SCHEMA_H

#include "db_core.h"

int db_schema_ensure(sqlite3 *db, const char *schema_path);

#endif
