#define MODULE_NAME "DB"
#include "db_schema.h"
#include "log.h"

int db_schema_ensure(sqlite3 *db, const char *schema_path)
{
    if (!db || !schema_path) return OTSL_ERR_UNKNOWN;

    LOG_I("db_schema_ensure executing schema_path=%s", schema_path);

    int rc = db_exec_sql_file(db, schema_path);
    if (rc != OTSL_OK) {
        LOG_E("db_schema_ensure failed schema_path=%s", schema_path);
        return rc;
    }

    LOG_I("db_schema_ensure done");
    return OTSL_OK;
}
