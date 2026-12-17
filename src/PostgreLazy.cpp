#include "PostgreLazy.h"
#include "LazyOrm.h"
#include "SqlComposition.h"
#include "FilterSql.h"
#include <iostream>

namespace LazyOrm
{
namespace {
class PostgreHavingFilter : public WhereFilterPostgre {
public:
    explicit PostgreHavingFilter(const WhereFilter &filter) : WhereFilterPostgre(filter) {}
private:
    std::string leadingString() const override { return " HAVING "; }
};
}

PostgreLazy::PostgreLazy()
{
}

PostgreLazy::PostgreLazy(const AbstractLazy &abstractLaz)
{
    *this = abstractLaz;
}

void PostgreLazy::operator=(const AbstractLazy &abstractLaz)
{
    copyStateFrom(abstractLaz);
}

void PostgreLazy::operator=(const PostgreLazy &other)
{
    *this = static_cast<const AbstractLazy &>(other);
}

PostgreLazy::PostgreLazy(const std::string &table, const Query &queryType)
{
  setTableName(table);
  setQueryType(queryType);
}

ParameterizedQuery PostgreLazy::buildParameterized() const
{
    return parameterizedQuery(ParameterDialect::PostgreSQL);
}

AbstractLazy::ParameterDialect PostgreLazy::rawQueryDialect() const
{
    return ParameterDialect::PostgreSQL;
}

void PostgreLazy::setFilter(const PostgreFilteringLazy filter)
{
  mFilter=filter;
}

const WhereFilterPostgre PostgreLazy::getWhereFilterPostgre() const
{
    return mWhereFilter;
}

std::string PostgreLazy::insert_query() const
{
  std::vector<std::string> keys, values;

  for(const auto &[key, value] : mProperties)
  {
    bool ok = true;
    const auto k = SqlComposition::quoteIdentifier(key, SqlComposition::Dialect::PostgreSQL, false, false, false, &ok);
    const auto v = FilterSql::value(value, SqlComposition::Dialect::PostgreSQL, &ok);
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
  if(!mPrimaryKey.empty()){
      queryString.append(" returning "+mPrimaryKey);
  }
  queryString.append(";");
  return queryString;
}

std::string PostgreLazy::select_query() const
{
    std::vector<DbVariant> keys;
    for(const auto &[key, value] : mProperties)
    {
      (void)value;
      bool ok = true;
      const auto k = SqlComposition::quoteIdentifier(key, SqlComposition::Dialect::PostgreSQL, true, true, false, &ok);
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
        const auto whereSql = getWhereFilterPostgre().toString();
        if (whereSql.empty()) return {};
        SqlComposition::append(queryString, whereSql);
    }
    SqlComposition::append(queryString, mFilter.groupString());
    if (!mHavingFilter.empty()) {
        const auto havingSql = PostgreHavingFilter(mHavingFilter).toString();
        if (havingSql.empty()) return {};
        SqlComposition::append(queryString, havingSql);
    }
    SqlComposition::append(queryString, mFilter.orderbyString());
    SqlComposition::append(queryString, mFilter.limitString());
    queryString.append(";");
    return queryString;
}

std::string PostgreLazy::update_query() const
{
    std::vector<std::string> updates;
    for(const auto &[key, value] : mProperties)
    {
      bool ok = true;
      const auto k = SqlComposition::quoteIdentifier(key, SqlComposition::Dialect::PostgreSQL, false, false, false, &ok);
      const auto v = FilterSql::value(value, SqlComposition::Dialect::PostgreSQL, &ok);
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
        const auto whereSql = getWhereFilterPostgre().toString();
        if (whereSql.empty()) return {};
        SqlComposition::append(queryString, whereSql);
    }
    queryString.append(";");
    return queryString;
}

std::string PostgreLazy::delete_query() const
{
    std::string queryString;
    queryString = "DELETE FROM ";
    queryString.append(mTableName);
    queryString.append(" ");
    if (!mWhereFilter.empty()) {
        const auto whereSql = getWhereFilterPostgre().toString();
        if (whereSql.empty()) return {};
        SqlComposition::append(queryString, whereSql);
    }
    SqlComposition::append(queryString, " ;");
    return queryString;
}

std::string PostgreLazy::bulk_insert_query() const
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
    const auto k = SqlComposition::quoteIdentifier(key, SqlComposition::Dialect::PostgreSQL, false, false, false, &ok);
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
      const auto v = FilterSql::value(value, SqlComposition::Dialect::PostgreSQL, &ok);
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

void PostgreLazy::appendFilter(const Filters &filter, DbVariant dbVariant)
{
    mFilter.appendFilter(filter, dbVariant);
}

std::string PostgreLazy::contains_query() const
{
    std::string queryString = "SELECT CASE WHEN COUNT(*) > 0 THEN TRUE ELSE FALSE END AS \"contains\" FROM ";
    queryString.append(mTableName);
    if (!mWhereFilter.empty()) {
        const auto whereSql = getWhereFilterPostgre().toString();
        if (whereSql.empty()) return {};
        queryString.append(whereSql);
    }
    queryString.append(";");
    return queryString;
}

std::string PostgreLazy::count_query() const
{
    std::string queryString = "SELECT COUNT(*) AS \"count\" FROM ";
    queryString.append(mTableName);
    if (!mWhereFilter.empty()) {
        const auto whereSql = getWhereFilterPostgre().toString();
        if (whereSql.empty()) return {};
        queryString.append(whereSql);
    }
    queryString.append(";");
    return queryString;
}

std::string PostgreLazy::insert_update_query() const
{
    std::vector<std::string> keys, values;

    for(const auto &[key, value] : mProperties)
    {
        if(key.isUpdate())
        {
            continue;
        }
        bool ok = true;
        const auto k = SqlComposition::quoteIdentifier(key, SqlComposition::Dialect::PostgreSQL, false, false, false, &ok);
        const auto v = FilterSql::value(value, SqlComposition::Dialect::PostgreSQL, &ok);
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
            const auto k = SqlComposition::quoteUpdateIdentifier(key, SqlComposition::Dialect::PostgreSQL, false, &ok);
            const auto v = FilterSql::value(value, SqlComposition::Dialect::PostgreSQL, &ok);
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
                DbVariant(uk), SqlComposition::Dialect::PostgreSQL, false, false, false, &ok);
            if (!ok) return {};
            conflictColumns.push_back(quoted);
        }
        queryString.append("ON CONFLICT ("+ string_join(",", conflictColumns) +") DO UPDATE SET ");
        queryString.append(string_join(",",updates));
    }
    queryString.append(";");
    return queryString;
}

std::string PostgreLazy::insert_ignore_query() const
{
    std::vector<std::string> keys, values;

    for(const auto &[key, value] : mProperties)
    {
        bool ok = true;
        const auto k = SqlComposition::quoteIdentifier(key, SqlComposition::Dialect::PostgreSQL, false, false, false, &ok);
        const auto v = FilterSql::value(value, SqlComposition::Dialect::PostgreSQL, &ok);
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
    queryString.append("ON CONFLICT DO NOTHING");
    if (!mPrimaryKey.empty()) {
        queryString.append(" returning " + mPrimaryKey);
    }
    queryString.append(";");
    return queryString;
}

std::string PostgreLazy::bulk_update_query() const
{
    std::vector<DbVariant> columns, updateColumns;
    if(!prepareBulkUpdate(columns, updateColumns))
    {
        return {};
    }

    const std::string targetTable = bulkUpdateTargetTable(DoubleQuote);
    const std::string quotedStaging = DbVariant(bulkUpdateStagingName()).setDoubleQuote();
    const std::string quotedPrimaryKey = DbVariant(mPrimaryKey).setDoubleQuote();

    // Populate the staging table, never the original target table.
    std::vector<std::string> keys;
    for(const auto &column : columns)
    {
        keys.push_back(column.setDoubleQuote());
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
    updateQuery.append("UPDATE "+ targetTable +" t SET ");
    std::vector<std::string> assignments;
    for(const auto &column : updateColumns)
    {
        const auto &quotedColumn = column.setDoubleQuote();
        assignments.push_back(quotedColumn +" = u."+ quotedColumn);
    }
    updateQuery.append(string_join(",", assignments));
    updateQuery.append(" FROM "+ quotedStaging +" u");
    updateQuery.append(" WHERE t."+ quotedPrimaryKey +" = u."+ quotedPrimaryKey);
    // The user filter restricts target rows; it must not restrict the join.
    if(mWhereFilter.empty())
    {
        updateQuery.append(" ");
    }
    else
    {
        const auto whereSql = bulkUpdateWhereString("t", " AND ", DoubleQuote);
        if (whereSql.empty()) return {};
        updateQuery.append(whereSql);
    }
    updateQuery.append(";");

    const std::string &dropTempTableQuery = "DROP TABLE IF EXISTS pg_temp."+ quotedStaging +";";
    const std::string &createTempTableQuery = "CREATE TEMPORARY TABLE "+ quotedStaging +" (LIKE "+ targetTable +");";
    const std::string &insertQuery = "INSERT INTO "+ quotedStaging
            +" ("+string_join(",",keys)+") VALUES "+ string_join(",", rows) +" ;";

    return dropTempTableQuery +" \n"+ createTempTableQuery +" \n"+ insertQuery +" \n"+ updateQuery +" \n"+ dropTempTableQuery;
}

std::list<std::string> PostgreLazy::count_queries() const
{
    const std::string distinct = "[DISTINCT]";

    std::list<std::string> list;
    for(const auto &countItem : mCounts){
        bool ok = true;
        if(countItem.startsWith(distinct)){
            DbVariant newCountItem = countItem.toString().substr(distinct.size());
            const std::string quoted = SqlComposition::quoteIdentifier(
                newCountItem, SqlComposition::Dialect::PostgreSQL, true, true, false, &ok);
            if (!ok || quoted.empty()) return {};
            list.push_back( "COUNT(DISTINCT " + quoted + ")" );
        } else {
            const std::string quoted = SqlComposition::quoteIdentifier(
                countItem, SqlComposition::Dialect::PostgreSQL, true, true, false, &ok);
            if (!ok || quoted.empty()) return {};
            list.push_back( "COUNT(" + quoted + ")" );
        }
    }
    return list;
}


}
