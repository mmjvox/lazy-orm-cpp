#include "MariadbLazy.h"
#include "SqlComposition.h"
#include "FilterSql.h"

namespace LazyOrm
{

MariadbLazy::MariadbLazy()
{
}

MariadbLazy::MariadbLazy(const AbstractLazy &abstractLaz)
{
    *this = abstractLaz;
}

void MariadbLazy::operator=(const AbstractLazy &abstractLaz)
{
    copyStateFrom(abstractLaz);
}

void MariadbLazy::operator=(const MariadbLazy &other)
{
    *this = static_cast<const AbstractLazy &>(other);
}

MariadbLazy::MariadbLazy(const std::string &table, const Query &queryType)
{
  setTableName(table);
  setQueryType(queryType);
}

ParameterizedQuery MariadbLazy::buildParameterized() const
{
    return parameterizedQuery(ParameterDialect::MariaDB);
}

AbstractLazy::ParameterDialect MariadbLazy::rawQueryDialect() const
{
    return ParameterDialect::MariaDB;
}

void MariadbLazy::setFilter(const MariadbFilteringLazy filter)
{
  mFilter=filter;
}

std::string MariadbLazy::insert_query() const
{
  std::vector<std::string> keys, values;

  for(const auto &[key, value] : mProperties)
  {
    bool ok = true;
    const auto k = SqlComposition::quoteIdentifier(key, SqlComposition::Dialect::MariaDB, false, false, false, &ok);
    const auto v = FilterSql::value(value, SqlComposition::Dialect::MariaDB, &ok);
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

std::string MariadbLazy::select_query() const
{
    std::vector<DbVariant> keys;
    for(const auto &[key, value] : mProperties)
    {
      (void)value;
      bool ok = true;
      const auto k = SqlComposition::quoteIdentifier(key, SqlComposition::Dialect::MariaDB, true, true, false, &ok);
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
        const auto whereSql = mWhereFilter.toString();
        if (whereSql.empty()) return {};
        SqlComposition::append(queryString, whereSql);
    }
    SqlComposition::append(queryString, mFilter.groupString());
    if (!mHavingFilter.empty()) {
        const auto havingSql = mHavingFilter.toString();
        if (havingSql.empty()) return {};
        SqlComposition::append(queryString, havingSql);
    }
    SqlComposition::append(queryString, mFilter.orderbyString());
    SqlComposition::append(queryString, mFilter.limitString());
    queryString.append(";");
    return queryString;
}

std::string MariadbLazy::update_query() const
{
    std::vector<std::string> updates;
    for(const auto &[key, value] : mProperties)
    {
      bool ok = true;
      const auto k = SqlComposition::quoteIdentifier(key, SqlComposition::Dialect::MariaDB, false, false, false, &ok);
      const auto v = FilterSql::value(value, SqlComposition::Dialect::MariaDB, &ok);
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
        const auto whereSql = mWhereFilter.toString();
        if (whereSql.empty()) return {};
        SqlComposition::append(queryString, whereSql);
    }
    SqlComposition::append(queryString, mFilter.orderbyString());
    SqlComposition::append(queryString, mFilter.limitString());
    queryString.append(";");
    return queryString;
}

std::string MariadbLazy::delete_query() const
{
    std::string queryString;
    queryString = "DELETE FROM ";
    queryString.append(mTableName);
    queryString.append(" ");
    if (!mWhereFilter.empty()) {
        const auto whereSql = mWhereFilter.toString();
        if (whereSql.empty()) return {};
        SqlComposition::append(queryString, whereSql);
    }
    SqlComposition::append(queryString, mFilter.orderbyString());
    SqlComposition::append(queryString, mFilter.limitString());
    SqlComposition::append(queryString, " ;");
    return queryString;
}

std::string MariadbLazy::bulk_insert_query() const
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
    const auto k = SqlComposition::quoteIdentifier(key, SqlComposition::Dialect::MariaDB, false, false, false, &ok);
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
        const auto v = FilterSql::value(value, SqlComposition::Dialect::MariaDB, &ok);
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

std::string MariadbLazy::insert_update_query() const
{
  std::vector<std::string> keys, values;

  for(const auto &[key, value] : mProperties)
  {
    if(key.isUpdate())
    {
      continue;
    }
    bool ok = true;
    const auto k = SqlComposition::quoteIdentifier(key, SqlComposition::Dialect::MariaDB, false, false, false, &ok);
    const auto v = FilterSql::value(value, SqlComposition::Dialect::MariaDB, &ok);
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
      const auto k = SqlComposition::quoteUpdateIdentifier(key, SqlComposition::Dialect::MariaDB, false, &ok);
      const auto v = FilterSql::value(value, SqlComposition::Dialect::MariaDB, &ok);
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
  if(!updates.empty())
  {
    queryString.append("ON DUPLICATE KEY UPDATE ");
    queryString.append(string_join(",",updates));
  }
  queryString.append(";");
  return queryString;
}

std::string MariadbLazy::insert_ignore_query() const
{
  std::vector<std::string> keys, values;

  for(const auto &[key, value] : mProperties)
  {
    bool ok = true;
    const auto k = SqlComposition::quoteIdentifier(key, SqlComposition::Dialect::MariaDB, false, false, false, &ok);
    const auto v = FilterSql::value(value, SqlComposition::Dialect::MariaDB, &ok);
    if (!ok) return {};
    keys.push_back(k);
    values.push_back(v);
  }

  std::string queryString;
  queryString = "INSERT IGNORE INTO ";
  queryString.append(mTableName);
  queryString.append(" ("+string_join(",",keys)+") ");
  queryString.append("VALUES");
  queryString.append(" ("+string_join(",",values)+") ");
  queryString.append(";");
  return queryString;
}

void MariadbLazy::appendFilter(const Filters &filter, DbVariant dbVariant)
{
    mFilter.appendFilter(filter, dbVariant);
}

std::string MariadbLazy::bulk_update_query() const
{
    std::vector<DbVariant> columns, updateColumns;
    if(!prepareBulkUpdate(columns, updateColumns))
    {
        return {};
    }

    const std::string targetTable = bulkUpdateTargetTable(BackTick);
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

    std::string updateQuery;
    updateQuery.append("UPDATE "+ targetTable +" t JOIN "+ quotedStaging);
    updateQuery.append(" u ON t."+ quotedPrimaryKey +" = u."+ quotedPrimaryKey);
    updateQuery.append(" SET ");
    std::vector<std::string> assignments;
    for(const auto &column : updateColumns)
    {
        const auto &quotedColumn = column.setBackTick();
        assignments.push_back("t."+ quotedColumn +" = u."+ quotedColumn);
    }
    updateQuery.append(string_join(",", assignments));
    if(mWhereFilter.empty())
    {
        updateQuery.append(" ");
    }
    else
    {
        const auto whereSql = bulkUpdateWhereString("t", " WHERE ", BackTick);
        if (whereSql.empty()) return {};
        updateQuery.append(whereSql);
    }
    updateQuery.append(";");

    const std::string &dropTempTableQuery = "DROP TEMPORARY TABLE IF EXISTS "+ quotedStaging +";";
    const std::string &createTempTableQuery = "CREATE TEMPORARY TABLE "+ quotedStaging +" LIKE "+ targetTable +";";
    const std::string &insertQuery = "INSERT INTO "+ quotedStaging
            +" ("+string_join(",",keys)+") VALUES "+ string_join(",", rows) +" ;";

    return dropTempTableQuery +" \n"+ createTempTableQuery +" \n"+ insertQuery +" \n"+ updateQuery +" \n"+ dropTempTableQuery;
}


}
