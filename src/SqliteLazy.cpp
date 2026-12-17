#include "SqliteLazy.h"
#include "MariadbLazy.h"
#include "SqlComposition.h"
#include "FilterSql.h"

namespace LazyOrm
{
namespace {
class SqliteWhereFilter : public WhereFilter {
public:
    explicit SqliteWhereFilter(const WhereFilter &filter) : WhereFilter(filter) {}
private:
    std::string string_join(const std::string &delimiter, const std::vector<DbVariant> &container) const override {
        (void)delimiter;
        bool ok = true;
        const std::string rendered = FilterSql::condition(container, SqlComposition::Dialect::SQLite, {}, &ok);
        return ok ? rendered : std::string{};
    }
};

class SqliteHavingFilter : public SqliteWhereFilter {
public:
    explicit SqliteHavingFilter(const WhereFilter &filter) : SqliteWhereFilter(filter) {}
private:
    std::string leadingString() const override { return " HAVING "; }
};
}

SqliteLazy::SqliteLazy()
{
}

SqliteLazy::SqliteLazy(const AbstractLazy &abstractLaz)
{
    *this = abstractLaz;
}

void SqliteLazy::operator=(const AbstractLazy &abstractLaz)
{
    copyStateFrom(abstractLaz);
}

void SqliteLazy::operator=(const SqliteLazy &other)
{
    *this = static_cast<const AbstractLazy &>(other);
}

SqliteLazy::SqliteLazy(const std::string &table, const Query &queryType)
{
  setTableName(table);
  setQueryType(queryType);
}

ParameterizedQuery SqliteLazy::buildParameterized() const
{
    return parameterizedQuery(ParameterDialect::SQLite);
}

AbstractLazy::ParameterDialect SqliteLazy::rawQueryDialect() const
{
    return ParameterDialect::SQLite;
}

void SqliteLazy::setFilter(const SqliteFilteringLazy filter)
{
  mFilter=filter;
}

std::string SqliteLazy::insert_query() const
{
  std::vector<std::string> keys, values;

  for(const auto &[key, value] : mProperties)
  {
    bool ok = true;
    const auto k = SqlComposition::quoteIdentifier(key, SqlComposition::Dialect::SQLite, false, false, false, &ok);
    const auto v = FilterSql::value(value, SqlComposition::Dialect::SQLite, &ok);
    if (!ok) return {};
    keys.push_back(k);
    values.push_back(v);
  }

  std::string queryString;
  queryString = "INSERT INTO ";
  queryString.append(mTableName);
  queryString.append(" ("+string_join(",",keys)+") ");
  queryString.append("VALUES");
  queryString.append(" ("+string_join(",",values)+") ");
  queryString.append(";");
  return queryString;
}

std::string SqliteLazy::select_query() const
{
    std::vector<DbVariant> keys;
    for(const auto &[key, value] : mProperties)
    {
      (void)value;
      bool ok = true;
      const auto k = SqlComposition::quoteIdentifier(key, SqlComposition::Dialect::SQLite, true, true, false, &ok);
      if (!ok) return {};
      keys.push_back(k);
    }

    if(!mCounts.empty()){
        const auto counts = count_queries();
        if (counts.size() != mCounts.size()) return {};
        for(const auto &countItem : counts){
            keys.push_back(countItem);
        }
    }

    std::string queryString;
    queryString = mQueryType == SELECT_DISTINCT? "SELECT DISTINCT " : "SELECT ";
    queryString.append(string_join(",",keys));
    queryString.append(" FROM ");
    queryString.append(mTableName);
    if (!mWhereFilter.empty()) {
        const auto whereSql = SqliteWhereFilter(mWhereFilter).toString();
        if (whereSql.empty()) return {};
        SqlComposition::append(queryString, whereSql);
    }
    SqlComposition::append(queryString, mFilter.groupString());
    if (!mHavingFilter.empty()) {
        const auto havingSql = SqliteHavingFilter(mHavingFilter).toString();
        if (havingSql.empty()) return {};
        SqlComposition::append(queryString, havingSql);
    }
    SqlComposition::append(queryString, mFilter.orderbyString());
    SqlComposition::append(queryString, mFilter.limitString());
    queryString.append(";");
    return queryString;
}

std::string SqliteLazy::update_query() const
{
    std::vector<std::string> updates;
    for(const auto &[key, value] : mProperties)
    {
      bool ok = true;
      const auto k = SqlComposition::quoteIdentifier(key, SqlComposition::Dialect::SQLite, false, false, false, &ok);
      const auto v = FilterSql::value(value, SqlComposition::Dialect::SQLite, &ok);
      if (!ok) return {};
      updates.push_back(k + "=" + v);
    }

    std::string queryString;
    queryString = "UPDATE ";
    queryString.append(mTableName);
    queryString.append(" SET ");
    queryString.append(string_join(",",updates));
    queryString.append(" ");
    if (!mWhereFilter.empty()) {
        const auto whereSql = SqliteWhereFilter(mWhereFilter).toString();
        if (whereSql.empty()) return {};
        SqlComposition::append(queryString, whereSql);
    }
    SqlComposition::append(queryString, mFilter.orderbyString());
    SqlComposition::append(queryString, mFilter.limitString());
    queryString.append(";");
    return queryString;
}

std::string SqliteLazy::delete_query() const
{
    std::string queryString;
    queryString = "DELETE FROM ";
    queryString.append(mTableName);
    queryString.append(" ");
    if (!mWhereFilter.empty()) {
        const auto whereSql = SqliteWhereFilter(mWhereFilter).toString();
        if (whereSql.empty()) return {};
        SqlComposition::append(queryString, whereSql);
    }
    SqlComposition::append(queryString, mFilter.orderbyString());
    SqlComposition::append(queryString, mFilter.limitString());
    SqlComposition::append(queryString, " ;");
    return queryString;
}

std::string SqliteLazy::bulk_insert_query() const
{
  if(!bulkInsertRowsValid())
  {
      return {};
  }

  std::vector<std::string> keys, values;

  auto &firstRow = mBatchProperties.front();

  for(const auto &[key, value] : firstRow)
  {
    (void)value;
    bool ok = true;
    const auto k = SqlComposition::quoteIdentifier(key, SqlComposition::Dialect::SQLite, false, false, false, &ok);
    if (!ok) return {};
    keys.push_back(k);
  }

  for(const auto &mapItem : mBatchProperties)
  {
    std::vector<std::string> rowValues;
    for(const auto &[key, value] : mapItem)
    {
      (void)key;
      bool ok = true;
      const auto v = FilterSql::value(value, SqlComposition::Dialect::SQLite, &ok);
      if (!ok) return {};
      rowValues.push_back(v);
    }
    values.push_back("("+string_join(",",rowValues)+")");
  }

  std::string queryString;
  queryString = "INSERT INTO ";
  queryString.append(mTableName);
  queryString.append(" ("+string_join(",",keys)+") ");
  queryString.append("VALUES");
  queryString.append(" "+string_join(",",values)+" ");
  queryString.append(";");
  return queryString;
}

void SqliteLazy::appendFilter(const Filters &filter, DbVariant dbVariant)
{
    mFilter.appendFilter(filter, dbVariant);
}

std::string SqliteLazy::insert_update_query() const
{
    std::vector<std::string> keys, values;

    for(const auto &[key, value] : mProperties)
    {
        if(key.isUpdate())
        {
            continue;
        }
        bool ok = true;
        const auto k = SqlComposition::quoteIdentifier(key, SqlComposition::Dialect::SQLite, false, false, false, &ok);
        const auto v = FilterSql::value(value, SqlComposition::Dialect::SQLite, &ok);
        if (!ok) return {};
        keys.push_back(k);
        values.push_back(v);
    }

    std::vector<std::string> updates;
    for(const auto &[key, value] : mProperties)
    {
        if(key.isUpdate())
        {
            bool ok = true;
            const auto k = SqlComposition::quoteUpdateIdentifier(key, SqlComposition::Dialect::SQLite, false, &ok);
            const auto v = FilterSql::value(value, SqlComposition::Dialect::SQLite, &ok);
            if (!ok) return {};
            updates.push_back(k + "=" + v);
        }
    }

    std::string queryString;
    queryString = "INSERT INTO ";
    queryString.append(mTableName);
    queryString.append(" ("+string_join(",",keys)+") ");
    queryString.append("VALUES");
    queryString.append(" ("+string_join(",",values)+") ");
    if(!updates.empty() && !mUniqueKeys.empty())
    {
        std::vector<std::string> conflictColumns;
        for (const auto &uk : mUniqueKeys) {
            bool ok = true;
            const auto quoted = SqlComposition::quoteIdentifier(
                DbVariant(uk), SqlComposition::Dialect::SQLite, false, false, false, &ok);
            if (!ok) return {};
            conflictColumns.push_back(quoted);
        }
        queryString.append("ON CONFLICT ("+ string_join(",", conflictColumns) +") DO UPDATE SET ");
        queryString.append(string_join(",",updates));
    }
    queryString.append(";");
    return queryString;
}

std::string SqliteLazy::insert_ignore_query() const
{
    std::vector<std::string> keys, values;

    for(const auto &[key, value] : mProperties)
    {
        bool ok = true;
        const auto k = SqlComposition::quoteIdentifier(key, SqlComposition::Dialect::SQLite, false, false, true, &ok);
        const auto v = FilterSql::value(value, SqlComposition::Dialect::SQLite, &ok);
        if (!ok) return {};
        keys.push_back(k);
        values.push_back(v);
    }

    std::string queryString;
    queryString = "INSERT OR IGNORE INTO ";
    queryString.append(mTableName);
    queryString.append(" ("+string_join(",",keys)+") ");
    queryString.append("VALUES");
    queryString.append(" ("+string_join(",",values)+") ");
    queryString.append(";");
    return queryString;
}

std::string SqliteLazy::bulk_update_query() const
{
    std::vector<DbVariant> columns, updateColumns;
    if(!prepareBulkUpdate(columns, updateColumns))
    {
        return {};
    }

    const std::string targetTable = bulkUpdateTargetTable(BackTick);
    const std::string targetRef = bulkUpdateTargetRef(BackTick);
    const std::string quotedStaging = DbVariant(bulkUpdateStagingName()).setBackTick();
    const std::string quotedPrimaryKey = DbVariant(mPrimaryKey).setBackTick();

    // Populate the staging table, never the original target table.
    std::vector<std::string> keys;
    for(const auto &column : columns)
    {
        keys.push_back(column.setBackTick());
    }
    std::vector<std::string> rows;
    for(const auto &row : mBatchProperties)
    {
        std::vector<std::string> rowValues;
        for(const auto &[key, value] : row)
        {
            (void)key;
            const auto rendered = bulkUpdateValue(value);
            if (rendered.empty()) return {};
            rowValues.push_back(rendered);
        }
        rows.push_back("("+string_join(",",rowValues)+")");
    }

    // SQLite has no UPDATE ... JOIN, and UPDATE ... FROM requires SQLite
    // 3.33+. Correlated subqueries work on every SQLite 3.x version. The
    // EXISTS guard ensures target rows absent from the staging table are
    // never overwritten with NULL.
    std::string updateQuery;
    updateQuery.append("UPDATE "+ targetTable +" SET ");
    std::vector<std::string> assignments;
    for(const auto &column : updateColumns)
    {
        const auto &quotedColumn = column.setBackTick();
        assignments.push_back(quotedColumn +" = (SELECT u."+ quotedColumn
                              +" FROM "+ quotedStaging +" u WHERE u."+ quotedPrimaryKey
                              +" = "+ targetRef +"."+ quotedPrimaryKey +")");
    }
    updateQuery.append(string_join(",", assignments));
    updateQuery.append(" WHERE EXISTS (SELECT 1 FROM "+ quotedStaging
                       +" u WHERE u."+ quotedPrimaryKey +" = "+ targetRef +"."+ quotedPrimaryKey +")");
    if(mWhereFilter.empty())
    {
        updateQuery.append(" ");
    }
    else
    {
        const auto whereSql = bulkUpdateWhereString("", " AND ", BackTick);
        if (whereSql.empty()) return {};
        updateQuery.append(whereSql);
    }
    updateQuery.append(";");

    const std::string &dropTempTableQuery = "DROP TABLE IF EXISTS temp."+ quotedStaging +";";
    const std::string &createTempTableQuery = "CREATE TEMPORARY TABLE "+ quotedStaging
            +" ("+ string_join(",", keys) +");";
    const std::string &insertQuery = "INSERT INTO "+ quotedStaging
            +" ("+string_join(",",keys)+") VALUES "+ string_join(",", rows) +" ;";

    return dropTempTableQuery +" \n"+ createTempTableQuery +" \n"+ insertQuery +" \n"+ updateQuery +" \n"+ dropTempTableQuery;
}


}
