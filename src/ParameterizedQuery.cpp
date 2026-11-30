#include "AbstractLazy.h"
#include "RawQueryHelper.h"
#include "FilterSql.h"
#include "SqlComposition.h"

#include <algorithm>
#include <charconv>
#include <cctype>
#include <utility>

namespace LazyOrm {
namespace {

std::string join(const std::vector<std::string> &items, const std::string &delimiter)
{
    std::string result;
    for (size_t i = 0; i < items.size(); ++i) {
        if (i != 0) {
            result.append(delimiter);
        }
        result.append(items[i]);
    }
    return result;
}

std::string trim(std::string value)
{
    const auto first = value.find_first_not_of(" \t\n\r");
    if (first == std::string::npos) {
        return {};
    }
    const auto last = value.find_last_not_of(" \t\n\r");
    return value.substr(first, last - first + 1);
}

DbVariant limitValue(const DbVariant &value)
{
    if (value.typeName() != "string") {
        return value;
    }

    const std::string text = trim(value.toString());
    long long number = 0;
    const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), number);
    if (error == std::errc() && end == text.data() + text.size()) {
        return number;
    }
    return value;
}

class ParameterizedBuilder
{
    AbstractLazy::ParameterDialect mDialect;
    ParameterizedQuery &mQuery;
    std::string mConditionAlias;
    bool mBulkMode;

    bool postgreSQL() const { return mDialect == AbstractLazy::ParameterDialect::PostgreSQL; }
    bool mariaDB() const { return mDialect == AbstractLazy::ParameterDialect::MariaDB; }

    std::string bind(const DbVariant &value)
    {
        if (value.typeName() == "string") {
            const std::string text = value.toString();
            if (text.starts_with("[no']") || text.starts_with("[no`]")) {
                return text.substr(5);
            }
        }

        mQuery.params.push_back(value);
        if (postgreSQL()) {
            return "$" + std::to_string(mQuery.params.size());
        }
        return "?";
    }

    std::string quote(const DbVariant &identifier) const
    {
        return postgreSQL() ? identifier.setDoubleQuote() : identifier.setBackTick();
    }

    std::string identifier(const DbVariant &value) const
    {
        return mConditionAlias.empty() ? quote(value) : mConditionAlias + "." + quote(value);
    }

    static bool nullOperand(const DbVariant &value)
    {
        return value.typeName().empty() ||
               (value.typeName() == "string" && value.toLowerString() == "null");
    }

    std::string operand(const DbVariant &value)
    {
        // Ordinary DbVariant SQL values retain the legacy NULL/boolean string
        // sentinels. Bulk UPDATE deliberately has its separate typed contract.
        if (!mBulkMode && nullOperand(value)) {
            return bind(DbVariant{});
        }
        if (!mBulkMode && value.typeName() == "string") {
            const auto lower = value.toLowerString();
            if (lower == "true" || lower == "false") {
                return bind(DbVariant(lower == "true"));
            }
        }
        return bind(value);
    }

    std::string condition(const std::vector<DbVariant> &items)
    {
        if (items.size() == 1) {
            return items[0].toString();
        }

        if (items.size() == 2) {
            const bool isNull = nullOperand(items[1]);
            return identifier(items[0]) + (isNull ? " IS NULL" : " = " + operand(items[1]));
        }

        if (items.size() == 3) {
            const std::string operation = items[1].toLowerString();
            if ((operation == "is" || operation == "is not") && nullOperand(items[2])) {
                return identifier(items[0]) + " " + items[1].toString() + " NULL";
            }
            if ((operation == "in" || operation == "not in") && items[2].isList()) {
                std::vector<std::string> placeholders;
                for (const auto &value : items[2].toList()) {
                    placeholders.push_back(operand(value));
                }
                return identifier(items[0]) + " " + items[1].toString() + " (" + join(placeholders, ",") + ")";
            }
            return identifier(items[0]) + " " + items[1].toString() + " " + operand(items[2]);
        }

        if (items.size() == 5 && items[1].toLowerString() == "between") {
            const std::string lower = operand(items[2]);
            const std::string upper = operand(items[4]);
            return identifier(items[0]) + " " + items[1].toString() + " " + lower +
                   " " + items[3].toString() + " " + upper;
        }

        std::vector<std::string> fragments;
        for (const auto &item : items) {
            fragments.push_back(item.toString());
        }
        return join(fragments, " ");
    }

    std::string nestedFilter(const WhereFilter &filter)
    {
        if (!filter.nestedWhereFilters().empty()) {
            std::string result;
            for (const auto &child : filter.nestedWhereFilters()) {
                result.append(nestedFilter(child));
            }
            if (filter.nestedWhereFilters().size() > 1) {
                return "(" + result + ")";
            }
            return result;
        }

        std::string result;
        for (const auto &items : filter.nestedDbVariant()) {
            if (items.size() == 1) {
                result.append(" " + items[0].toString() + " ");
            } else {
                result.append("(" + condition(items) + ")");
            }
        }
        return result;
    }

    std::string filter(const WhereFilter &where, const std::string &leading)
    {
        if (!mBulkMode) {
            const auto body = FilterSql::render(where, [this](const auto &items) {
                return condition(items);
            });
            return body.empty() ? "" : leading + body + " ";
        }
        if (where.empty()) {
            return {};
        }

        std::string body;
        if (!where.nestedWhereFilters().empty()) {
            for (const auto &child : where.nestedWhereFilters()) {
                body.append(nestedFilter(child));
            }
            if (where.nestedWhereFilters().size() > 1) {
                body = "(" + body + ")";
            }
        } else {
            for (const auto &items : where.nestedDbVariant()) {
                if (items.size() == 1) {
                    body.append(" " + items[0].toString() + " ");
                } else {
                    body.append(condition(items));
                }
            }
        }
        return leading + body + " ";
    }

    std::string limit(const FilterVariant &conditions)
    {
        const auto parsed = SqlComposition::limit(conditions);
        auto values = parsed.values;
        if (!parsed.valid || values.empty()) {
            return {};
        }

        if (parsed.comma && (mariaDB() || (!postgreSQL() && parsed.scalar)) && values.size() == 2) {
            std::swap(values[0], values[1]);
        }

        const auto renderValue = [this](const DbVariant &value) {
            const auto numeric = limitValue(value);
            // LIMIT strings have always accepted raw SQL expressions. Bind
            // numeric values, but do not turn e.g. "1 + 2" into a string value.
            return numeric.typeName() == "string" ? value.toString() : bind(numeric);
        };
        std::string result = " LIMIT " + renderValue(values[0]);
        if (values.size() >= 2) {
            result.append(" OFFSET " + renderValue(values[1]));
        }
        return result.append(" ");
    }

public:
    ParameterizedBuilder(AbstractLazy::ParameterDialect dialect, ParameterizedQuery &query, bool bulkMode)
        : mDialect(dialect), mQuery(query), mBulkMode(bulkMode)
    {
    }

    std::string value(const DbVariant &input)
    {
        return operand(input);
    }

    std::string where(const WhereFilter &filterValue, const std::string &leading = " WHERE ")
    {
        return filter(filterValue, leading);
    }

    std::string whereAliased(const WhereFilter &filterValue, const std::string &alias,
                             const std::string &leading = " WHERE ")
    {
        mConditionAlias = alias;
        const std::string result = filter(filterValue, leading);
        mConditionAlias.clear();
        return result;
    }

    std::string having(const HavingFilter &filterValue)
    {
        return filter(filterValue, " HAVING ");
    }

    std::string pagination(const FilterVariant &conditions)
    {
        return limit(conditions);
    }

    std::string insertValues(const std::map<DbVariant, DbVariant> &properties, bool skipUpdates,
                             std::vector<std::string> *columns = nullptr)
    {
        std::vector<std::string> placeholders;
        for (const auto &[key, value] : properties) {
            if (skipUpdates && key.isUpdate()) {
                continue;
            }
            if (columns != nullptr) {
                columns->push_back(quote(key));
            }
            placeholders.push_back(operand(value));
        }
        return "(" + join(placeholders, ",") + ")";
    }

    std::string updates(const std::map<DbVariant, DbVariant> &properties, bool onlyMarked)
    {
        std::vector<std::string> assignments;
        for (const auto &[key, value] : properties) {
            if (onlyMarked && !key.isUpdate()) {
                continue;
            }
            assignments.push_back(quote(key) + "=" + operand(value));
        }
        return join(assignments, ",");
    }

    std::string identifiers(const std::map<DbVariant, DbVariant> &properties)
    {
        std::vector<std::string> columns;
        for (const auto &[key, value] : properties) {
            columns.push_back(key.toString() == "*" ? "*" : quote(key));
        }
        return join(columns, ",");
    }

    std::string conflictKeys(const std::vector<std::string> &keys)
    {
        std::vector<std::string> columns;
        for (const auto &key : keys) {
            columns.push_back(quote(key));
        }
        return join(columns, ",");
    }
};

}

ParameterizedQuery AbstractLazy::parameterizedQuery(ParameterDialect dialect) const
{
    if (!queryCompositionValid(dialect)) {
        return {};
    }
    ParameterizedQuery result;
    ParameterizedBuilder builder(dialect, result, mQueryType == BULK_UPDATE);
    const bool postgreSQL = dialect == ParameterDialect::PostgreSQL;
    const bool mariaDB = dialect == ParameterDialect::MariaDB;
    const bool sqlite = dialect == ParameterDialect::SQLite;
    const auto appendFilters = [&]() {
        SqlComposition::append(result.sql, getFilter().groupByString());
        SqlComposition::append(result.sql, builder.having(mHavingFilter));
        SqlComposition::append(result.sql, getFilter().orderByString());
        SqlComposition::append(result.sql, builder.pagination(getFilter().limitConditions()));
    };

    switch (mQueryType) {
    case INSERT:
    case INSERT_IGNORE: {
        std::vector<std::string> columns;
        if (mQueryType == INSERT_IGNORE) {
            result.sql = mariaDB ? "INSERT IGNORE INTO " : (sqlite ? "INSERT OR IGNORE INTO " : "INSERT INTO ");
        } else {
            result.sql = "INSERT INTO ";
        }
        result.sql.append(mTabeName + " (");
        const std::string values = builder.insertValues(mProperties, false, &columns);
        result.sql.append(join(columns, ",") + ") VALUES " + values + " ");
        if (postgreSQL && mQueryType == INSERT_IGNORE) {
            result.sql.append("ON CONFLICT DO NOTHING");
            if (!mPrimaryKey.empty()) {
                result.sql.append(" returning " + mPrimaryKey);
            }
        } else if (postgreSQL && !mPrimaryKey.empty()) {
            result.sql.append(" returning " + mPrimaryKey);
        }
        result.sql.append(";");
        return result;
    }
    case INSERT_UPDATE: {
        std::vector<std::string> columns;
        result.sql = "INSERT INTO " + mTabeName + " (";
        const std::string values = builder.insertValues(mProperties, true, &columns);
        result.sql.append(join(columns, ",") + ") VALUES " + values + " ");
        const bool conflictSyntax = postgreSQL || sqlite;
        const std::string updates = (mariaDB || !mUniqueKeys.empty()) ? builder.updates(mProperties, true) : "";
        if (!updates.empty() && (conflictSyntax ? !mUniqueKeys.empty() : true)) {
            result.sql.append(conflictSyntax ? "ON CONFLICT (" : "ON DUPLICATE KEY UPDATE ");
            if (conflictSyntax) {
                result.sql.append(builder.conflictKeys(mUniqueKeys) + ") DO UPDATE SET ");
            }
            result.sql.append(updates);
        }
        result.sql.append(";");
        return result;
    }
    case BULK_INSERT: {
        if (mBatchProperties.empty()) {
            return {};
        }

        const auto &firstRow = mBatchProperties.front();
        if (firstRow.empty()) {
            return {};
        }
        std::vector<std::string> columns;
        std::vector<std::string> columnNames;
        for (const auto &[key, value] : firstRow) {
            columns.push_back(postgreSQL ? key.setDoubleQuote() : key.setBackTick());
            columnNames.push_back(key.toCleanString());
        }

        std::vector<std::string> rows;
        for (const auto &row : mBatchProperties) {
            if (row.size() != firstRow.size()) {
                return {};
            }
            auto column = columnNames.begin();
            std::vector<std::string> placeholders;
            for (const auto &[key, value] : row) {
                if (column == columnNames.end() || key.toCleanString() != *column) {
                    return {};
                }
                ++column;
                placeholders.push_back(builder.value(value));
            }
            rows.push_back("(" + join(placeholders, ",") + ")");
        }

        result.sql = "INSERT INTO " + mTabeName + " (" + join(columns, ",") + ") VALUES " +
                     join(rows, ",") + " ;";
        return result;
    }
    case BULK_UPDATE: {
        std::vector<DbVariant> columns, updateColumns;
        if (!prepareBulkUpdate(columns, updateColumns)) {
            return {};
        }

        const QuoteType tableQuote = postgreSQL ? DoubleQuote : BackTick;
        const std::string targetTable = bulkUpdateTargetTable(tableQuote);
        const std::string targetRef = bulkUpdateTargetRef(tableQuote);
        const auto quoteIdentifier = [&](const DbVariant &identifier) {
            return postgreSQL ? identifier.setDoubleQuote() : identifier.setBackTick();
        };
        const std::string quotedStaging = quoteIdentifier(DbVariant(bulkUpdateStagingName()));
        const std::string quotedPrimaryKey = quoteIdentifier(DbVariant(mPrimaryKey));

        std::vector<std::string> quotedColumns;
        for (const auto &column : columns) {
            quotedColumns.push_back(quoteIdentifier(column));
        }

        // Batch values are bound row-major; the WHERE filter values follow.
        std::vector<std::string> rows;
        for (const auto &row : mBatchProperties) {
            std::vector<std::string> placeholders;
            for (const auto &[key, value] : row) {
                placeholders.push_back(builder.value(value));
            }
            rows.push_back("(" + join(placeholders, ",") + ")");
        }

        std::string dropSql;
        std::string sql;
        if (postgreSQL) {
            dropSql = "DROP TABLE IF EXISTS pg_temp." + quotedStaging + " ;";
            sql = dropSql;
            sql.append(" CREATE TEMPORARY TABLE " + quotedStaging + " (LIKE " + targetTable + ") ;");
        } else if (mariaDB) {
            dropSql = "DROP TEMPORARY TABLE IF EXISTS " + quotedStaging + " ;";
            sql = dropSql;
            sql.append(" CREATE TEMPORARY TABLE " + quotedStaging + " LIKE " + targetTable + " ;");
        } else {
            dropSql = "DROP TABLE IF EXISTS temp." + quotedStaging + " ;";
            sql = dropSql;
            sql.append(" CREATE TEMPORARY TABLE " + quotedStaging + " (" + join(quotedColumns, ",") + ") ;");
        }

        sql.append(" INSERT INTO " + quotedStaging + " (" + join(quotedColumns, ",") +
                   ") VALUES " + join(rows, ",") + " ;");

        if (postgreSQL) {
            std::vector<std::string> assignments;
            for (const auto &column : updateColumns) {
                const std::string quotedColumn = quoteIdentifier(column);
                assignments.push_back(quotedColumn + " = u." + quotedColumn);
            }
            sql.append(" UPDATE " + targetTable + " t SET " + join(assignments, ",") +
                       " FROM " + quotedStaging + " u WHERE t." + quotedPrimaryKey +
                       " = u." + quotedPrimaryKey);
            sql.append(builder.whereAliased(mWhereFilter, "t", " AND "));
            SqlComposition::append(sql, " ;");
        } else if (mariaDB) {
            std::vector<std::string> assignments;
            for (const auto &column : updateColumns) {
                const std::string quotedColumn = quoteIdentifier(column);
                assignments.push_back("t." + quotedColumn + " = u." + quotedColumn);
            }
            sql.append(" UPDATE " + targetTable + " t JOIN " + quotedStaging +
                       " u ON t." + quotedPrimaryKey + " = u." + quotedPrimaryKey +
                       " SET " + join(assignments, ","));
            sql.append(builder.whereAliased(mWhereFilter, "t"));
            SqlComposition::append(sql, " ;");
        } else {
            // SQLite has no UPDATE ... JOIN and UPDATE ... FROM needs 3.33+;
            // correlated subqueries work on every SQLite 3.x version. The
            // EXISTS guard ensures target rows absent from the staging table
            // are never overwritten with NULL.
            std::vector<std::string> correlated;
            for (const auto &column : updateColumns) {
                const std::string quotedColumn = quoteIdentifier(column);
                correlated.push_back(quotedColumn + " = (SELECT u." + quotedColumn +
                                     " FROM " + quotedStaging + " u WHERE u." + quotedPrimaryKey +
                                     " = " + targetRef + "." + quotedPrimaryKey + ")");
            }
            sql.append(" UPDATE " + targetTable + " SET " + join(correlated, ","));
            sql.append(" WHERE EXISTS (SELECT 1 FROM " + quotedStaging + " u WHERE u." +
                       quotedPrimaryKey + " = " + targetRef + "." + quotedPrimaryKey + ")");
            sql.append(mWhereFilter.empty() ? " " : builder.where(mWhereFilter, " AND "));
            SqlComposition::append(sql, " ;");
        }

        sql.append(" " + dropSql);

        result.sql = sql;
        return result;
    }
    case SELECT:
    case SELECT_DISTINCT: {
        result.sql = mQueryType == SELECT_DISTINCT ? "SELECT DISTINCT " : "SELECT ";
        result.sql.append(builder.identifiers(mProperties));
        if (!mCounts.empty()) {
            std::vector<std::string> counts;
            for (const auto &count : count_queries()) {
                counts.push_back(count);
            }
            if (!mProperties.empty()) {
                result.sql.append(",");
            }
            result.sql.append(join(counts, ","));
        }
        result.sql.append(" FROM " + mTabeName);
        result.sql.append(builder.where(mWhereFilter));
        appendFilters();
        result.sql.append(";");
        return result;
    }
    case UPDATE:
        result.sql = "UPDATE " + mTabeName + " SET " + builder.updates(mProperties, false) + " ";
        SqlComposition::append(result.sql, builder.where(mWhereFilter));
        SqlComposition::append(result.sql, getFilter().orderByString());
        SqlComposition::append(result.sql, builder.pagination(getFilter().limitConditions()));
        result.sql.append(";");
        return result;
    case DELETE:
        result.sql = "DELETE FROM " + mTabeName + " ";
        SqlComposition::append(result.sql, builder.where(mWhereFilter));
        SqlComposition::append(result.sql, getFilter().orderByString());
        SqlComposition::append(result.sql, builder.pagination(getFilter().limitConditions()));
        SqlComposition::append(result.sql, " ;");
        return result;
    case CONTAINS:
        result.sql = "SELECT CASE WHEN COUNT(*) > 0 THEN TRUE ELSE FALSE END AS \"contains\" FROM " + mTabeName;
        result.sql.append(builder.where(mWhereFilter));
        result.sql.append(";");
        return result;
    case COUNT:
        result.sql = "SELECT COUNT(*) AS \"count\" FROM " + mTabeName;
        result.sql.append(builder.where(mWhereFilter));
        result.sql.append(";");
        return result;
    case RAW_QUERY: {
        // Parameters follow std::map key order, using mShorthandKeys to
        // distinguish key-only shorthand entries from explicit key/value pairs.
        // PostgreSQL accepts numbered $N placeholders; MariaDB and SQLite
        // accept positional ? placeholders only. The SQL text is passed
        // through unchanged; values are only ever bound, never interpolated.
        RawQuery::Dialect rawDialect = RawQuery::Dialect::SQLite;
        if (postgreSQL) {
            rawDialect = RawQuery::Dialect::PostgreSQL;
        } else if (mariaDB) {
            rawDialect = RawQuery::Dialect::MariaDB;
        }
        const RawQuery::ScanResult scanResult = RawQuery::scan(mTabeName, rawDialect);
        if (!scanResult.valid) {
            return {};
        }
        const std::vector<RawQuery::ResolvedParameter> resolved =
            RawQuery::resolveParameters(mProperties, mShorthandKeys);
        const bool contractSatisfied = postgreSQL
            ? RawQuery::numberedContractSatisfied(scanResult, resolved.size())
            : RawQuery::positionalContractSatisfied(scanResult, resolved.size());
        if (!contractSatisfied) {
            return {};
        }
        result.sql = mTabeName;
        result.params.reserve(resolved.size());
        for (const auto &entry : resolved) {
            result.params.push_back(entry.value);
        }
        return result;
    }
    default:
        return {};
    }
}

}
