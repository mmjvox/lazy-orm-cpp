#include "AbstractLazy.h"
#include "RawQueryHelper.h"
#include "SqlComposition.h"
#include "FilterSql.h"
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <iomanip>
#include <set>
#include <sstream>

namespace LazyOrm {

const char *AbstractLazy::version = lazy_orm_version;

AbstractLazy &AbstractLazy::operator=(const AbstractLazy &other)
{
    if (this != &other) {
        copyStateFrom(other);
    }
    return *this;
}

void AbstractLazy::copyStateFrom(const AbstractLazy &other)
{
    if (this == &other) return;
    auto table = other.mTableName;
    auto properties = other.mProperties;
    auto shorthand = other.mShorthandKeys;
    auto batches = other.mBatchProperties;
    auto primary = other.mPrimaryKey;
    auto unique = other.mUniqueKeys;
    auto counts = other.mCounts;
    auto where = other.mWhereFilter;
    auto having = other.mHavingFilter;
    // Filter assignment stages its own copies. Only nonthrowing swaps follow.
    getCurrentFilters() = other.getFilter();
    mQueryType = other.mQueryType;
    mTableName.swap(table);
    mProperties.swap(properties);
    mShorthandKeys.swap(shorthand);
    mBatchProperties.swap(batches);
    mPrimaryKey.swap(primary);
    mUniqueKeys.swap(unique);
    mCounts.swap(counts);
    // Direct WhereFilter assignment appends, so replace both trees by swap.
    mWhereFilter.mNestedDbVariant.swap(where.mNestedDbVariant);
    mWhereFilter.mNestedWhereFilters.swap(where.mNestedWhereFilters);
    mHavingFilter.mNestedDbVariant.swap(having.mNestedDbVariant);
    mHavingFilter.mNestedWhereFilters.swap(having.mNestedWhereFilters);
}

void AbstractLazy::setTableName(const std::string &name)
{
  mTableName = name;
}

void AbstractLazy::setTabeName(const std::string &name)
{
  setTableName(name);
}

namespace {

SqlComposition::Dialect toCompositionDialect(AbstractLazy::ParameterDialect dialect)
{
    switch (dialect) {
    case AbstractLazy::ParameterDialect::PostgreSQL:
        return SqlComposition::Dialect::PostgreSQL;
    case AbstractLazy::ParameterDialect::SQLite:
        return SqlComposition::Dialect::SQLite;
    case AbstractLazy::ParameterDialect::MariaDB:
    default:
        return SqlComposition::Dialect::MariaDB;
    }
}

bool filterStructurallyValid(const WhereFilter &filter, SqlComposition::Dialect dialect)
{
    bool ok = true;
    const std::string rendered = FilterSql::render(filter, [&](const auto &items) -> std::string {
        if (items.size() == 1) {
            if (items[0].isList()) {
                ok = false;
                return {};
            }
            const std::string raw = items[0].toString();
            if (SqlComposition::containsNullByte(raw)) {
                ok = false;
                return {};
            }
            return raw;
        }
        if (items.size() == 2) {
            SqlComposition::quoteIdentifier(items[0], dialect, false, true, false, &ok);
            if (!ok || items[1].isList()) {
                ok = false;
                return {};
            }
            return "ok";
        }
        if (items.size() == 3) {
            bool opValid = true;
            const std::string op = FilterSql::collapseWhitespace(items[1], &opValid);
            const std::string lowerOp = FilterSql::toLowerAscii(op);
            if (!opValid || !FilterSql::isValidWhereOperator(lowerOp)) {
                ok = false;
                return {};
            }
            SqlComposition::quoteIdentifier(items[0], dialect, false, true, false, &ok);
            if (!ok) {
                return {};
            }
            if (items[2].isList()) {
                if (lowerOp != "in" && lowerOp != "not in") {
                    ok = false;
                    return {};
                }
                const auto list = items[2].toList();
                // Empty IN()/NOT IN() is valid SQLite syntax, but a syntax error
                // in MariaDB and PostgreSQL.
                if (list.empty() && dialect != SqlComposition::Dialect::SQLite) {
                    ok = false;
                    return {};
                }
                for (const auto &elem : list) {
                    if (elem.isList()) {
                        ok = false;
                        return {};
                    }
                }
            }
            return "ok";
        }
        if (items.size() == 5) {
            bool op1Valid = true;
            bool op2Valid = true;
            const std::string lowerOp1 = FilterSql::toLowerAscii(FilterSql::collapseWhitespace(items[1], &op1Valid));
            const std::string lowerOp2 = FilterSql::toLowerAscii(FilterSql::collapseWhitespace(items[3], &op2Valid));
            if (!op1Valid || !op2Valid ||
                (lowerOp1 != "between" && lowerOp1 != "not between") ||
                lowerOp2 != "and") {
                ok = false;
                return {};
            }
            SqlComposition::quoteIdentifier(items[0], dialect, false, true, false, &ok);
            if (!ok || items[2].isList() || items[4].isList()) {
                ok = false;
                return {};
            }
            return "ok";
        }
        ok = false;
        return {};
    }, false, false, &ok);
    return ok && !rendered.empty();
}

} // namespace

bool AbstractLazy::queryCompositionValid(ParameterDialect dialect) const
{
    if (dialect != ParameterDialect::MariaDB && dialect != ParameterDialect::PostgreSQL &&
        dialect != ParameterDialect::SQLite) return false;
    const auto compDialect = toCompositionDialect(dialect);
    const bool readsWhere = mQueryType == SELECT || mQueryType == SELECT_DISTINCT ||
        mQueryType == UPDATE || mQueryType == DELETE || mQueryType == COUNT ||
        mQueryType == CONTAINS || mQueryType == BULK_UPDATE;
    if (readsWhere && !mWhereFilter.empty() && !filterStructurallyValid(mWhereFilter, compDialect)) {
        return false;
    }
    if ((mQueryType == SELECT || mQueryType == SELECT_DISTINCT) &&
        !mHavingFilter.empty() && !filterStructurallyValid(mHavingFilter, compDialect)) {
        return false;
    }
    if (mQueryType == BULK_UPDATE) {
        // The staging update can apply WHERE only. Never silently discard
        // a requested restriction or ordering when mutating the batch.
        return mHavingFilter.empty() && getFilter().groupConditions().empty() &&
               getFilter().orderConditions().empty() && getFilter().limitConditions().empty();
    }
    if (mQueryType == RAW_QUERY || mQueryType == UNDEFINED || mQueryType == INIT) {
        return true;
    }
    std::string schema, table;
    if (!SqlComposition::parseTableIdentifier(mTableName, schema, table)) {
        return false;
    }
    if (mQueryType == SELECT || mQueryType == SELECT_DISTINCT) {
        if (mProperties.empty() && mCounts.empty()) {
            return false;
        }
        if (!SqlComposition::limit(getFilter().limitConditions()).valid) {
            return false;
        }
        if (!getFilter().orderConditions().empty() && getFilter().orderByString().empty()) {
            return false;
        }
        if (!getFilter().groupConditions().empty() && getFilter().groupByString().empty()) {
            return false;
        }
        for (const auto &[key, value] : mProperties) {
            (void)value;
            bool ok = true;
            SqlComposition::quoteIdentifier(key, compDialect, true, true, false, &ok);
            if (!ok) {
                return false;
            }
        }
        const std::string distinct = "[DISTINCT]";
        for (const auto &countItem : mCounts) {
            bool ok = true;
            if (countItem.startsWith(distinct)) {
                const std::string inner = countItem.toString().substr(distinct.size());
                SqlComposition::quoteIdentifier(DbVariant(inner), compDialect, true, true, false, &ok);
            } else {
                SqlComposition::quoteIdentifier(countItem, compDialect, true, true, false, &ok);
            }
            if (!ok) {
                return false;
            }
        }
        return true;
    }
    if (mQueryType != UPDATE && mQueryType != DELETE) {
        if (mQueryType == INSERT || mQueryType == INSERT_IGNORE || mQueryType == INSERT_UPDATE) {
            if (dialect != ParameterDialect::MariaDB) {
                const bool hasInsertable = std::any_of(mProperties.begin(), mProperties.end(), [this](const auto &property) {
                    return mQueryType != INSERT_UPDATE || !property.first.isUpdate();
                });
                if (!hasInsertable) {
                    return false;
                }
            }
            if (dialect == ParameterDialect::PostgreSQL &&
                (mQueryType == INSERT || mQueryType == INSERT_IGNORE) &&
                !mPrimaryKey.empty() &&
                !SqlComposition::isValidIdentifierComponent(mPrimaryKey)) {
                return false;
            }
            if (mQueryType == INSERT_UPDATE && dialect != ParameterDialect::MariaDB) {
                for (const auto &uniqueKey : mUniqueKeys) {
                    bool ok = true;
                    SqlComposition::quoteIdentifier(DbVariant(uniqueKey), compDialect, false, false, false, &ok);
                    if (!ok) {
                        return false;
                    }
                }
            }
            for (const auto &[key, value] : mProperties) {
                bool ok = true;
                if (mQueryType == INSERT_UPDATE) {
                    SqlComposition::quoteUpdateIdentifier(key, compDialect, false, &ok);
                } else {
                    SqlComposition::quoteIdentifier(key, compDialect, false, false, false, &ok);
                }
                if (!ok || value.isList()) {
                    return false;
                }
            }
        }
        return true;
    }
    if ((mQueryType == UPDATE && mProperties.empty()) ||
        !getFilter().groupConditions().empty() || !mHavingFilter.empty()) {
        return false;
    }
    if (mQueryType == UPDATE) {
        for (const auto &[key, value] : mProperties) {
            bool ok = true;
            SqlComposition::quoteIdentifier(key, compDialect, false, false, false, &ok);
            if (!ok || value.isList()) {
                return false;
            }
        }
    }
    if (!getFilter().orderConditions().empty() && getFilter().orderByString().empty()) {
        return false;
    }
    const auto limit = SqlComposition::limit(getFilter().limitConditions());
    if (!limit.valid) {
        return false;
    }
    if (dialect == ParameterDialect::PostgreSQL) {
        return getFilter().orderConditions().empty() && limit.values.empty();
    }
    if (dialect == ParameterDialect::MariaDB) {
        return limit.values.size() <= 1;
    }
    // SQLite's optional UPDATE_DELETE_LIMIT extension requires LIMIT whenever
    // ORDER BY is used. Availability of that extension belongs to the caller.
    return getFilter().orderConditions().empty() || !limit.values.empty();
}


//std::string AbstractLazy::operator[](const std::string &key) const
//{

//  return "";
//}


DbVariant &AbstractLazy::operator[](const std::string &key)
{
    const DbVariant name(key);
    auto &value = mProperties[name];
    mShorthandKeys.erase(name);
    return value;
}

void AbstractLazy::setUniqueKeys(const std::initializer_list<std::string> &uniqueKeys)
{
    mUniqueKeys = uniqueKeys;
}

std::vector<std::string> & AbstractLazy::operator[](const LazyOrm::Unique_Keys &uniqueKeys){
    return mUniqueKeys;
}

void AbstractLazy::enableDistinctSelect(bool distinct){
    if(mQueryType == SELECT and distinct){
        mQueryType = SELECT_DISTINCT;
    }
    else if(mQueryType == SELECT_DISTINCT and !distinct){
        mQueryType = SELECT;
    }
}

void AbstractLazy::setCountType(std::initializer_list<LazyOrm::DbVariant> countFields)
{
    mCounts = countFields;
}

std::list<LazyOrm::DbVariant> &AbstractLazy::operator[](const Count &count){
    return mCounts;
}

void AbstractLazy::setQueryType(LazyOrm::Query queryType)
{
  mQueryType = queryType;
}

std::string & AbstractLazy::operator[](const Query &queryType)
{
  mQueryType = queryType;
  return mTableName;
}

std::string AbstractLazy::tableName() const
{
    return mTableName;
}

std::string AbstractLazy::tabeName() const
{
    return tableName();
}

std::map<DbVariant, DbVariant> AbstractLazy::properties() const
{
    return mProperties;
}

std::list<std::map<DbVariant, DbVariant> > AbstractLazy::batchProperties() const
{
    return mBatchProperties;
}

Query AbstractLazy::queryType() const
{
    return mQueryType;
}

std::string AbstractLazy::string_join(const std::string &delimiter, const std::vector<std::string> &container, QuoteType quote) const
{
  size_t size = container.size();
  size_t endPos = container.size()-1;
  std::string output;
  for(size_t i = 0; i < size; ++i) {
      switch (quote) {
      case SingleQuote:
          output.append("'"+container[i]+"'");
          break;
      case DoubleQuote:
          output.append("\""+container[i]+"\"");
          break;
      case BackTick:
          output.append("`"+container[i]+"`");
          break;
      case NoQuote:
      default:
          output.append(container[i]);
          break;
      }
      if(i!=endPos){
          output.append(delimiter);
      }
  }
  return output;
}

std::string AbstractLazy::string_join(const std::string &delimiter, const std::vector<DbVariant> &container, QuoteType quote) const
{
  size_t size = container.size();
  size_t endPos = container.size()-1;
  std::string output;
  for(size_t i = 0; i < size; ++i) {
      switch (quote) {
      case SingleQuote:
          output.append(container[i].setQuote());
          break;
      case DoubleQuote:
          output.append(container[i].setDoubleQuote());
          break;
      case BackTick:
          output.append(container[i].setBackTick());
          break;
      case NoQuote:
      default:
          output.append(container[i].toString());
          break;
      }
      if(i!=endPos){
          output.append(delimiter);
      }
  }
  return output;
}

bool AbstractLazy::appendPropAsCount(DbVariant prop)
{
    // RAW_QUERY keys are parameter labels or shorthand data, even when
    // their spelling coincides with a SELECT aggregate.
    if (mQueryType == RAW_QUERY) return false;
    std::string countKey = prop.toString();
    countKey.erase(std::remove_if(countKey.begin(), countKey.end(),
        [](unsigned char ch) { return std::isspace(ch); }), countKey.end());
    if(DbVariant(countKey).startsWith("count(", false)){
        std::string propStr = prop.toString();
        size_t start = propStr.find('(');
        size_t end = propStr.find(')');
        if (start != std::string::npos && end != std::string::npos && start < end) {
            mCounts.push_back( propStr.substr(start + 1, end - start - 1) );
            return true;
        }
    }

    return false;
}

namespace {

bool isValidBulkIdentifierComponent(const std::string &component)
{
    return SqlComposition::isValidIdentifierComponent(component);
}

bool parseBulkTableIdentifier(const std::string &tableName,
                              std::string &schema,
                              std::string &table)
{
    return SqlComposition::parseTableIdentifier(tableName, schema, table);
}

std::string quoteBulkComponent(const std::string &component, int quoteType)
{
    switch (quoteType) {
    case 2: // DoubleQuote
        return "\"" + component + "\"";
    case 3: // BackTick
        return "`" + component + "`";
    default:
        return component;
    }
}

std::string fnv1aHex8(const std::string &input)
{
    std::uint64_t hash = 14695981039346656037ULL;
    for(unsigned char ch : input)
    {
        hash ^= ch;
        hash *= 1099511628211ULL;
    }
    std::ostringstream oss;
    oss.exceptions(std::ios::badbit | std::ios::failbit);
    oss << std::hex << std::setw(8) << std::setfill('0')
        << static_cast<std::uint32_t>(hash ^ (hash >> 32));
    return oss.str();
}

bool isDisallowedBulkRawMarker(const std::string &text)
{
    return text.starts_with("[no']") ||
           text.starts_with("[no`]") ||
           text.starts_with("[func]") ||
           text.starts_with("[update]");
}

bool isValidBulkValue(const DbVariant &value)
{
    const std::string type = value.typeName();
    if(type == "list")
    {
        return false;
    }
    if(type == "string")
    {
        const std::string text = value.toString();
        if(text.starts_with("[no']") || text.starts_with("[no`]"))
        {
            return false;
        }
    }
    return true;
}

bool isValidBulkWhereOperator(const std::string &op)
{
    std::string lower;
    lower.reserve(op.size());
    for(unsigned char ch : op)
    {
        lower.push_back(static_cast<char>(std::tolower(ch)));
    }
    return lower == "=" || lower == "!=" || lower == "<>" ||
           lower == "<" || lower == "<=" || lower == ">" || lower == ">=" ||
           lower == "like" || lower == "not like" ||
           lower == "ilike" || lower == "not ilike" ||
           lower == "in" || lower == "not in" ||
           lower == "is" || lower == "is not";
}

bool isValidBulkWhereOperand(const DbVariant &operand)
{
    const std::string type = operand.typeName();
    if(type == "string")
    {
        return !isDisallowedBulkRawMarker(operand.toString());
    }
    if(type == "list")
    {
        for(const auto &elem : operand.toList())
        {
            if(elem.typeName() == "string" && isDisallowedBulkRawMarker(elem.toString()))
            {
                return false;
            }
        }
    }
    return true;
}

bool isValidBulkWhere(const WhereFilter &filter)
{
    if(!filter.nestedWhereFilters().empty())
    {
        for(const auto &child : filter.nestedWhereFilters())
        {
            if(!isValidBulkWhere(child))
            {
                return false;
            }
        }
    }

    for(const auto &items : filter.nestedDbVariant())
    {
        if(items.empty() || (items.size() == 1 && items[0].trim().empty()))
        {
            continue;
        }
        if(!FilterSql::logical(items).empty())
        {
            continue;
        }
        if(items.size() == 1)
        {
            return false; // Raw SQL remains outside the Bulk UPDATE contract.
        }
        if(items[0].typeName() != "string" || !isValidBulkIdentifierComponent(items[0].toString()))
        {
            return false;
        }
        if(items.size() == 2)
        {
            if(!isValidBulkWhereOperand(items[1]))
            {
                return false;
            }
            continue;
        }
        if(items.size() == 3)
        {
            if(items[1].typeName() != "string" ||
               !isValidBulkWhereOperator(items[1].toString()) ||
               !isValidBulkWhereOperand(items[2]))
            {
                return false;
            }
            continue;
        }
        if(items.size() == 5 &&
           items[1].typeName() == "string" && items[1].toLowerString() == "between" &&
           items[3].typeName() == "string" && items[3].toLowerString() == "and")
        {
            if(!isValidBulkWhereOperand(items[2]) || !isValidBulkWhereOperand(items[4]))
            {
                return false;
            }
            continue;
        }
        return false;
    }

    return true;
}

// Primary-key contract for Bulk UPDATE:
// All primary-key values in a batch must belong to a single SQL type category
// (Integer, Float, String, Boolean, or Blob). Mixing categories (e.g. int 1
// and string "1", or int 1 and double 1.0) is rejected conservatively because
// staging-table column coercion at the database can collapse mixed C++ types
// into duplicate keys and cause nondeterministic UPDATE FROM / JOIN results.
enum class BulkPrimaryKeyKind { Integer, Float, String, Boolean, Blob };

using BulkPrimaryKey = std::variant<std::string, long long, unsigned long long, long double, bool, BlobType>;

bool toBulkPrimaryKey(const DbVariant &value, BulkPrimaryKeyKind &kind, BulkPrimaryKey &out)
{
    const std::string type = value.typeName();
    if(type.empty() || type == "list")
    {
        return false;
    }
    if(type == "string")
    {
        if(value.toLowerString() == "null")
        {
            return false;
        }
        kind = BulkPrimaryKeyKind::String;
        out = value.toString();
        return true;
    }
    if(type == "int")
    {
        kind = BulkPrimaryKeyKind::Integer;
        const long long signedVal = value.toLongLong();
        if(signedVal < 0)
        {
            out = signedVal;
        }
        else
        {
            out = static_cast<unsigned long long>(signedVal);
        }
        return true;
    }
    if(type == "uint")
    {
        kind = BulkPrimaryKeyKind::Integer;
        out = value.toULongLong();
        return true;
    }
    if(type == "float")
    {
        long double floatVal = value.toLongDouble();
        if(std::isnan(floatVal))
        {
            return false;
        }
        if(floatVal == 0.0L)
        {
            floatVal = 0.0L;
        }
        kind = BulkPrimaryKeyKind::Float;
        out = floatVal;
        return true;
    }
    if(type == "boolean")
    {
        kind = BulkPrimaryKeyKind::Boolean;
        out = value.toBool();
        return true;
    }
    if(type == "blob")
    {
        kind = BulkPrimaryKeyKind::Blob;
        out = value.toBlob();
        return true;
    }
    return false;
}

} // namespace

bool AbstractLazy::prepareBulkUpdate(std::vector<DbVariant> &columns,
                                     std::vector<DbVariant> &updateColumns) const
{
    columns.clear();
    updateColumns.clear();

    std::string schema, table;
    if(!parseBulkTableIdentifier(mTableName, schema, table) ||
       !isValidBulkIdentifierComponent(mPrimaryKey) ||
       mBatchProperties.empty() ||
       !isValidBulkWhere(mWhereFilter))
    {
        return false;
    }

    const auto &firstRow = mBatchProperties.front();
    if(firstRow.empty())
    {
        return false;
    }

    for(const auto &[key, value] : firstRow)
    {
        if(key.typeName() != "string" || !isValidBulkIdentifierComponent(key.toString()))
        {
            return false;
        }
        columns.push_back(key);
    }

    const bool hasPrimaryKey = std::any_of(columns.begin(), columns.end(),
        [&](const DbVariant &column){ return column.toString() == mPrimaryKey; });
    if(!hasPrimaryKey)
    {
        return false;
    }

    if(columns.size() < 2)
    {
        // Primary key only: nothing to update.
        return false;
    }

    for(const auto &row : mBatchProperties)
    {
        if(row.size() != columns.size())
        {
            return false;
        }
        auto column = columns.begin();
        for(const auto &[key, value] : row)
        {
            if(key.typeName() != "string" ||
               key.toString() != column->toString() ||
               !isValidBulkValue(value))
            {
                return false;
            }
            ++column;
        }
    }

    // Reject NULL, mixed-type, or duplicate primary-key values.
    bool hasPrimaryKeyKind = false;
    BulkPrimaryKeyKind expectedKind = BulkPrimaryKeyKind::Integer;
    std::set<BulkPrimaryKey> seenPrimaryKeys;
    for(const auto &row : mBatchProperties)
    {
        for(const auto &[key, value] : row)
        {
            if(key.toString() == mPrimaryKey)
            {
                BulkPrimaryKeyKind kind;
                BulkPrimaryKey pk;
                if(!toBulkPrimaryKey(value, kind, pk))
                {
                    return false;
                }
                if(!hasPrimaryKeyKind)
                {
                    expectedKind = kind;
                    hasPrimaryKeyKind = true;
                }
                else if(kind != expectedKind)
                {
                    return false;
                }
                if(!seenPrimaryKeys.insert(pk).second)
                {
                    return false;
                }
                break;
            }
        }
    }

    for(const auto &column : columns)
    {
        if(column.toString() != mPrimaryKey)
        {
            updateColumns.push_back(column);
        }
    }

    return true;
}

bool AbstractLazy::bulkInsertRowsValid() const
{
    if(mBatchProperties.empty() || mBatchProperties.front().empty())
    {
        return false;
    }

    const auto &firstRow = mBatchProperties.front();
    std::vector<std::string> columnNames;
    columnNames.reserve(firstRow.size());
    for(const auto &[key, value] : firstRow)
    {
        bool ok = true;
        SqlComposition::quoteIdentifier(key, SqlComposition::Dialect::MariaDB, false, false, false, &ok);
        if(!ok || value.isList())
        {
            return false;
        }
        columnNames.push_back(key.toString());
    }

    for(const auto &row : mBatchProperties)
    {
        if(row.size() != columnNames.size())
        {
            return false;
        }

        auto column = columnNames.begin();
        for(const auto &[key, value] : row)
        {
            if(column == columnNames.end() || key.toString() != *column || value.isList())
            {
                return false;
            }
            ++column;
        }
    }

    return true;
}

std::string AbstractLazy::bulkUpdateStagingName() const
{
    std::string schema, table;
    if(!parseBulkTableIdentifier(mTableName, schema, table))
    {
        return {};
    }

    std::string name = "lazyormtemp_";
    if(!schema.empty())
    {
        name.append(schema).append("_");
    }
    name.append(table);

    // Keep within PostgreSQL's 63-byte NAMEDATALEN-1 limit (also valid in
    // MariaDB's 64-char limit and SQLite).
    constexpr size_t maxIdentifierLen = 63;
    if(name.size() > maxIdentifierLen)
    {
        name = name.substr(0, maxIdentifierLen - 9) + "_" + fnv1aHex8(mTableName);
    }
    return name;
}

std::string AbstractLazy::bulkUpdateTargetTable(QuoteType quote) const
{
    std::string schema, table;
    if(!parseBulkTableIdentifier(mTableName, schema, table))
    {
        return {};
    }
    if(schema.empty())
    {
        return quoteBulkComponent(table, static_cast<int>(quote));
    }
    return quoteBulkComponent(schema, static_cast<int>(quote)) + "." +
           quoteBulkComponent(table, static_cast<int>(quote));
}

std::string AbstractLazy::bulkUpdateTargetRef(QuoteType quote) const
{
    std::string schema, table;
    if(!parseBulkTableIdentifier(mTableName, schema, table))
    {
        return {};
    }
    return quoteBulkComponent(table, static_cast<int>(quote));
}

std::string AbstractLazy::bulkUpdateValue(const DbVariant &value) const
{
    bool ok = true;
    const std::string rendered = SqlComposition::quoteValue(
        value, toCompositionDialect(rawQueryDialect()), true, false, &ok);
    return ok ? rendered : std::string{};
}

std::string AbstractLazy::bulkUpdateWhereString(const std::string &alias,
                                                const std::string &leading,
                                                QuoteType quote) const
{
    (void)quote;
    if(mWhereFilter.empty())
    {
        return {};
    }

    const auto dialect = toCompositionDialect(rawQueryDialect());
    bool ok = true;
    const auto body = FilterSql::render(mWhereFilter, [&](const auto &items) {
        return FilterSql::condition(items, dialect, alias, &ok);
    }, true, false, &ok);
    if (!ok || body.empty()) {
        return {};
    }
    return leading + body + " ";
}


std::string AbstractLazy::contains_query() const
{
    std::string queryString = "SELECT CASE WHEN COUNT(*) > 0 THEN TRUE ELSE FALSE END AS \"contains\" FROM ";
    queryString.append(mTableName);
    if (!mWhereFilter.empty()) {
        const auto dialect = toCompositionDialect(rawQueryDialect());
        bool ok = true;
        const auto body = FilterSql::render(mWhereFilter, [&](const auto &items) {
            return FilterSql::condition(items, dialect, {}, &ok);
        }, false, false, &ok);
        if (!ok || body.empty()) return {};
        queryString.append(" WHERE " + body + " ");
    }
    queryString.append(";");
    return queryString;
}

std::string AbstractLazy::count_query() const
{
    std::string queryString = "SELECT COUNT(*) AS \"count\" FROM ";
    queryString.append(mTableName);
    if (!mWhereFilter.empty()) {
        const auto dialect = toCompositionDialect(rawQueryDialect());
        bool ok = true;
        const auto body = FilterSql::render(mWhereFilter, [&](const auto &items) {
            return FilterSql::condition(items, dialect, {}, &ok);
        }, false, false, &ok);
        if (!ok || body.empty()) return {};
        queryString.append(" WHERE " + body + " ");
    }
    queryString.append(";");
    return queryString;
}

AbstractLazy::ParameterDialect AbstractLazy::rawQueryDialect() const
{
    return ParameterDialect::MariaDB;
}

// RAW_QUERY substitution contract (regular queryString() path):
// - Parameters come from mProperties in std::map key order. Keys added
//   via key-only shorthand (`<< "value"` / `setProperties(vector<string>)`)
//   contribute their key; keyed entries contribute their value (including
//   explicit empty strings).
// - Scanning uses dialect-specific lexical rules from rawQueryDialect().
// - PostgreSQL uses numbered $N placeholders only (`1..N` complete, no gaps);
//   `?` is left untouched as a JSONB operator.
// - MariaDB and SQLite accept positional `?` placeholders or numbered `$N`
//   placeholders (not mixed in the same query).
// - Contract violations and malformed tokens produce an empty string.
std::string AbstractLazy::raw_query() const {
    RawQuery::Dialect dialect = RawQuery::Dialect::MariaDB;
    switch (rawQueryDialect()) {
    case ParameterDialect::PostgreSQL:
        dialect = RawQuery::Dialect::PostgreSQL;
        break;
    case ParameterDialect::SQLite:
        dialect = RawQuery::Dialect::SQLite;
        break;
    case ParameterDialect::MariaDB:
    default:
        dialect = RawQuery::Dialect::MariaDB;
        break;
    }

    const RawQuery::ScanResult scanResult = RawQuery::scan(mTableName, dialect);
    if (!scanResult.valid) {
        return {};
    }
    const std::vector<RawQuery::ResolvedParameter> params =
        RawQuery::resolveParameters(mProperties, mShorthandKeys);

    const bool numberedMode = dialect == RawQuery::Dialect::PostgreSQL ||
        std::any_of(scanResult.tokens.begin(), scanResult.tokens.end(),
            [](const RawQuery::PlaceholderToken &token) { return token.numbered; });

    const auto compDialect = toCompositionDialect(rawQueryDialect());
    const auto renderRawParam = [&](const RawQuery::ResolvedParameter &parameter, bool &ok) -> std::string {
        if (parameter.fromShorthand &&
            parameter.value.typeName() == "string" &&
            parameter.value.toString() == "*") {
            return "*";
        }
        return SqlComposition::quoteValue(parameter.value, compDialect, false, true, &ok);
    };

    if (numberedMode) {
        if (!RawQuery::numberedContractSatisfied(scanResult, params.size())) {
            return {};
        }
        std::ostringstream oss;
        oss.exceptions(std::ios::badbit | std::ios::failbit);
        size_t last = 0;
        for (const auto &token : scanResult.tokens) {
            bool ok = true;
            const std::string rendered = renderRawParam(params[token.index - 1], ok);
            if (!ok) {
                return {};
            }
            oss << mTableName.substr(last, token.position - last);
            oss << rendered;
            last = token.position + token.length;
        }
        oss << mTableName.substr(last);
        return oss.str();
    }

    if (!RawQuery::positionalContractSatisfied(scanResult, params.size())) {
        return {};
    }
    std::ostringstream oss;
    oss.exceptions(std::ios::badbit | std::ios::failbit);
    size_t last = 0;
    size_t index = 0;
    for (const auto &token : scanResult.tokens) {
        bool ok = true;
        const std::string rendered = renderRawParam(params[index++], ok);
        if (!ok) {
            return {};
        }
        oss << mTableName.substr(last, token.position - last);
        oss << rendered;
        last = token.position + token.length;
    }
    oss << mTableName.substr(last);
    return oss.str();
}

WhereFilter AbstractLazy::whereFilter() const
{
    return mWhereFilter;
}

HavingFilter AbstractLazy::havingFilter() const
{
    return mHavingFilter;
}

ParameterizedQuery AbstractLazy::buildParameterized() const
{
    return {};
}

std::string AbstractLazy::queryString() const
{
  if (!queryCompositionValid(rawQueryDialect())) {
      return {};
  }
  switch (mQueryType) {
  case INSERT:
      return insert_query();
  case SELECT:
  case SELECT_DISTINCT:
      return select_query();
  case UPDATE:
      return update_query();
  case DELETE:
    return delete_query();
  case INSERT_UPDATE:
    return insert_update_query();
  case BULK_INSERT:
    return bulk_insert_query();
  case INSERT_IGNORE:
    return insert_ignore_query();
  case BULK_UPDATE:
    return bulk_update_query();
  case CONTAINS:
      return contains_query();
  case COUNT:
      return count_query();
  case RAW_QUERY:
      return raw_query();
  default:
  break;
  }

  return {};
}

void AbstractLazy::setProperty(const std::string key, DbVariant value)
{
    const DbVariant name(key);
    if(!appendPropAsCount(name)){
        mProperties.insert_or_assign(name, std::move(value));
        mShorthandKeys.erase(name);
    }
}

void AbstractLazy::setProperties(const std::vector<std::string> &keys)
{
    for(const auto &key : keys)
    {
        *this << key;
    }
}

AbstractLazy & AbstractLazy::operator<<(const std::string &key)
{
    const DbVariant name(key);
    if(!appendPropAsCount(name)){
        const auto [entry, added] = mShorthandKeys.insert(name);
        try {
            mProperties.insert_or_assign(name, DbVariant(""));
        } catch (...) {
            if (added) mShorthandKeys.erase(entry);
            throw;
        }
    }
    return *this;
}

void AbstractLazy::setProperties(const std::initializer_list<std::pair<DbVariant, DbVariant>> items)
{
  for(const auto &item : items)
    {
        *this << item;
    }
}

void AbstractLazy::setProperties(const std::initializer_list<std::map<DbVariant, DbVariant> > list)
{
  decltype(mBatchProperties)(list).swap(mBatchProperties);
}

void AbstractLazy::setProperties(const std::list<std::map<DbVariant, DbVariant> > &list)
{
  decltype(mBatchProperties)(list).swap(mBatchProperties);
}

AbstractLazy &AbstractLazy::operator<<(const std::pair<DbVariant, DbVariant> &key_value)
{
    if(!appendPropAsCount(key_value.first)){
        mProperties.insert_or_assign(key_value.first, DbVariant(key_value.second));
        mShorthandKeys.erase(key_value.first);
    }

    return *this;
}

FilteringAbstractLazy& AbstractLazy::operator[](const LazyOrm::Filters &filter)
{
  return getCurrentFilters()[filter];
}

WhereFilter& AbstractLazy::operator[](const LazyOrm::NestedWhere &nestedWhere)
{
  return mWhereFilter;
}

void AbstractLazy::setNestedWhere(LazyOrm::WhereFilter nestedWhere){
    if(mWhereFilter != nestedWhere){
        mWhereFilter = nestedWhere;
    }
}

HavingFilter& AbstractLazy::operator[](const LazyOrm::Having &nestedHaving)
{
    return mHavingFilter;
}

void AbstractLazy::setNestedHaving(LazyOrm::HavingFilter nestedHaving){
    if(mHavingFilter != nestedHaving){
        mHavingFilter = nestedHaving;
    }
}

void AbstractLazy::setPrimaryKey(const std::string &primaryKey)
{
    this->mPrimaryKey = primaryKey;
}

std::string &AbstractLazy::operator[](const LazyOrm::Primary_Key &primaryKey)
{
    return mPrimaryKey;
}

std::string AbstractLazy::primaryKey() const
{
    return mPrimaryKey;
}

std::vector<std::string> AbstractLazy::uniqueKeys() const
{
    return mUniqueKeys;
}

void AbstractLazy::trim_consecutive_spaces(std::string &str) {
    auto new_end = std::unique(str.begin(), str.end(), [](char a, char b) {
        return a == ' ' && b == ' ';
    });
    str.erase(new_end, str.end());
}

std::string AbstractLazy::query_with_trim_consecutive_spaces() const
{
    // Compatibility name: generated separators are composed at their source.
    // SQL fragments, literals, identifiers and comments must remain opaque.
    return queryString();
}

std::list<std::string> AbstractLazy::count_queries() const
{
    const std::string distinct = "[DISTINCT]";
    const auto compDialect = toCompositionDialect(rawQueryDialect());

    std::list<std::string> list;
    for(const auto &countItem : mCounts){
        bool ok = true;
        if(countItem.startsWith(distinct)){
            DbVariant newCountItem = countItem.toString().substr(distinct.size());
            const std::string quoted = SqlComposition::quoteIdentifier(
                newCountItem, compDialect, true, true, false, &ok);
            if (!ok || quoted.empty()) return {};
            list.push_back( "COUNT(DISTINCT " + quoted + ")" );
        } else {
            const std::string quoted = SqlComposition::quoteIdentifier(
                countItem, compDialect, true, true, false, &ok);
            if (!ok || quoted.empty()) return {};
            list.push_back( "COUNT(" + quoted + ")" );
        }
    }
    return list;
}


//void AbstractLazy::operator=(const LazyOrm::FilterVariant &variant)
//{
////  mFilter.setFilter(variant);
//}

}
