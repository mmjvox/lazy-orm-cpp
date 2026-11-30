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
    mFilter = abstractLaz.getFilter();
}

void PostgreLazy::operator=(const PostgreLazy &other)
{
    *this = static_cast<const AbstractLazy &>(other);
}

PostgreLazy::PostgreLazy(const std::string &table, const Query &queryType)
{
  setTabeName(table);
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
    keys.push_back(key.setDoubleQuote());
    values.push_back(FilterSql::value(value));
  }

  std::string queryString;
  queryString = "INSERT INTO ";
  queryString.append(mTabeName);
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
      if(key.toString()=="*")
      {
        keys.push_back(key);
      }
      else
      {
        keys.push_back(key.setDoubleQuote());
      }
    }

    if(!mCounts.empty()){
        for(const auto &countItem : count_queries()){
            keys.push_back(countItem);
        }
    }

    std::string queryString;
    queryString = mQueryType == SELECT_DISTINCT? "SELECT DISTINCT " : "SELECT ";
    queryString.append(string_join(",",keys));
    queryString.append(" FROM ");
    queryString.append(mTabeName);
    SqlComposition::append(queryString, getWhereFilterPostgre().toString());
    SqlComposition::append(queryString, mFilter.groupString());
    SqlComposition::append(queryString, PostgreHavingFilter(mHavingFilter).toString());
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
      updates.push_back(key.setDoubleQuote()+"="+FilterSql::value(value));
    }

    std::string queryString;
    queryString = "UPDATE ";
    queryString.append(mTabeName);
    queryString.append(" SET ");
    queryString.append(string_join(",",updates));
    queryString.append(" ");
    SqlComposition::append(queryString, getWhereFilterPostgre().toString());
    queryString.append(";");
    return queryString;
}

std::string PostgreLazy::delete_query() const
{
    std::string queryString;
    queryString = "DELETE FROM ";
    queryString.append(mTabeName);
    queryString.append(" ");
    SqlComposition::append(queryString, getWhereFilterPostgre().toString());
    SqlComposition::append(queryString, " ;");
    return queryString;
}

std::string PostgreLazy::bulk_insert_query() const
{
  if(mBatchProperties.size()<1)
  {
      return {};
  }

  size_t columnsCount=0;
  std::vector<std::string> keys, values;

  auto &firstRow = mBatchProperties.front();
  columnsCount=firstRow.size();

  for(const auto &[key, value] : firstRow)
  {
    keys.push_back(key.setDoubleQuote());
  }

  for(const auto &mapItem : mBatchProperties)
  {
    if(columnsCount!=mapItem.size())
    {
        return {};
    }

    std::vector<std::string> rowValues;
    for(const auto &[key, value] : mapItem)
    {
      rowValues.push_back(FilterSql::value(value));
    }
    values.push_back("("+string_join(",",rowValues)+")");
  }

  std::string queryString;
  queryString = "INSERT INTO ";
  queryString.append(mTabeName);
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
    queryString.append(mTabeName);
    queryString.append(getWhereFilterPostgre().toString());
    queryString.append(";");
    return queryString;
}

std::string PostgreLazy::count_query() const
{
    std::string queryString = "SELECT COUNT(*) AS \"count\" FROM ";
    queryString.append(mTabeName);
    queryString.append(getWhereFilterPostgre().toString());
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
        keys.push_back(key.setDoubleQuote());
        values.push_back(FilterSql::value(value));
    }

    std::vector<std::string> updates;
    for(const auto &[key, value] : mProperties)
    {
        if(key.isUpdate())
        {
            updates.push_back(key.setDoubleQuote()+"="+FilterSql::value(value));
        }
    }

    std::string queryString;
    queryString = "INSERT INTO ";
    queryString.append(mTabeName);
    queryString.append(" ("+string_join(",",keys)+") ");
    queryString.append("VALUES");
    queryString.append(" ("+string_join(",",values)+") ");
    if(!updates.empty() && !mUniqueKeys.empty())
    {
        queryString.append("ON CONFLICT ("+ string_join(",",mUniqueKeys, QuoteType::DoubleQuote) +") DO UPDATE SET ");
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
        keys.push_back(key.setDoubleQuote());
        values.push_back(FilterSql::value(value));
    }

    std::string queryString;
    queryString = "INSERT INTO ";
    queryString.append(mTabeName);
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
            rowValues.push_back(bulkUpdateValue(value));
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
        updateQuery.append(bulkUpdateWhereString("t", " AND ", DoubleQuote));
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
        if(countItem.startsWith(distinct)){
            DbVariant newCountItem = countItem.toString().substr(distinct.size());
            list.push_back( "COUNT(DISTINCT "+newCountItem.setDoubleQuote()+")" );
        } else {
            list.push_back( "COUNT("+countItem.setDoubleQuote()+")" );
        }
    }
    return list;
}


}
