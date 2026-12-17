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
    SqlComposition::Dialect compDialect() const
    {
        if (postgreSQL()) return SqlComposition::Dialect::PostgreSQL;
        if (mariaDB()) return SqlComposition::Dialect::MariaDB;
        return SqlComposition::Dialect::SQLite;
    }

    std::string bind(const DbVariant &value, bool &ok)
    {
        if (value.isList()) {
            ok = false;
            return {};
        }
        if (value.typeName() == "string") {
            const std::string text = value.toString();
            if (text.starts_with("[no']") || text.starts_with("[no`]")) {
                const std::string expr = text.substr(5);
                if (SqlComposition::containsNullByte(expr)) {
                    ok = false;
                    return {};
                }
                return expr;
            }
        }

        mQuery.params.push_back(value);
        if (postgreSQL()) {
            return "$" + std::to_string(mQuery.params.size());
        }
        return "?";
    }

    std::string quote(const DbVariant &identifier, bool allowAlias = false, bool allowMarkers = false,
                      bool forceDoubleQuote = false, bool *ok = nullptr) const
    {
        return SqlComposition::quoteIdentifier(
            identifier, compDialect(), allowAlias, allowMarkers, forceDoubleQuote, ok);
    }

    std::string identifier(const DbVariant &value, bool *ok) const
    {
        const std::string quoted = quote(value, false, true, false, ok);
        if (ok && !*ok) {
            return {};
        }
        return mConditionAlias.empty() ? quoted : mConditionAlias + "." + quoted;
    }

    static bool nullOperand(const DbVariant &value)
    {
        return value.typeName().empty() ||
               (value.typeName() == "string" && value.toLowerString() == "null");
    }

    std::string operand(const DbVariant &value, bool conditionValue, bool &ok)
    {
        // Ordinary DbVariant SQL values retain the legacy NULL/boolean string
        // sentinels, including in Bulk UPDATE's WHERE. Staging values alone
        // retain Bulk UPDATE's separate typed contract.
        if ((!mBulkMode || conditionValue) && nullOperand(value)) {
            return bind(DbVariant{}, ok);
        }
        if ((!mBulkMode || conditionValue) && value.typeName() == "string") {
            const auto lower = value.toLowerString();
            if (lower == "true" || lower == "false") {
                return bind(DbVariant(lower == "true"), ok);
            }
        }
        return bind(value, ok);
    }

    std::string condition(const std::vector<DbVariant> &items, bool &ok)
    {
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
            const std::string ident = identifier(items[0], &ok);
            if (!ok) return {};
            const bool isNull = nullOperand(items[1]);
            if (isNull) {
                return ident + " IS NULL";
            }
            const std::string bound = operand(items[1], true, ok);
            if (!ok) return {};
            return ident + " = " + bound;
        }

        if (items.size() == 3) {
            bool opValid = true;
            const std::string op = FilterSql::collapseWhitespace(items[1], &opValid);
            const std::string lowerOp = FilterSql::toLowerAscii(op);
            if (!opValid || !FilterSql::isValidWhereOperator(lowerOp)) {
                ok = false;
                return {};
            }
            const std::string ident = identifier(items[0], &ok);
            if (!ok) return {};
            if ((lowerOp == "is" || lowerOp == "is not") && nullOperand(items[2])) {
                return ident + " " + op + " NULL";
            }
            if ((lowerOp == "in" || lowerOp == "not in") && items[2].isList()) {
                const auto list = items[2].toList();
                if (list.empty() && mDialect != AbstractLazy::ParameterDialect::SQLite) {
                    ok = false;
                    return {};
                }
                std::vector<std::string> placeholders;
                for (const auto &value : list) {
                    const std::string bound = operand(value, true, ok);
                    if (!ok) return {};
                    placeholders.push_back(bound);
                }
                return ident + " " + op + " (" + join(placeholders, ",") + ")";
            }
            if (items[2].isList()) {
                ok = false;
                return {};
            }
            const std::string bound = operand(items[2], true, ok);
            if (!ok) return {};
            return ident + " " + op + " " + bound;
        }

        if (items.size() == 5) {
            bool op1Valid = true;
            bool op2Valid = true;
            const std::string op1 = FilterSql::collapseWhitespace(items[1], &op1Valid);
            const std::string op2 = FilterSql::collapseWhitespace(items[3], &op2Valid);
            const std::string lowerOp1 = FilterSql::toLowerAscii(op1);
            const std::string lowerOp2 = FilterSql::toLowerAscii(op2);
            if (!op1Valid || !op2Valid ||
                (lowerOp1 != "between" && lowerOp1 != "not between") ||
                lowerOp2 != "and") {
                ok = false;
                return {};
            }
            const std::string ident = identifier(items[0], &ok);
            if (!ok) return {};
            const std::string lower = operand(items[2], true, ok);
            if (!ok) return {};
            const std::string upper = operand(items[4], true, ok);
            if (!ok) return {};
            return ident + " " + op1 + " " + lower + " " + op2 + " " + upper;
        }

        ok = false;
        return {};
    }

    std::string filter(const WhereFilter &where, const std::string &leading, bool &ok)
    {
        if (where.empty()) {
            return {};
        }
        const auto body = FilterSql::render(where, [this, &ok](const auto &items) {
            return condition(items, ok);
        }, mBulkMode, false, &ok);
        if (!ok || body.empty()) {
            ok = false;
            return {};
        }
        return leading + body + " ";
    }

    std::string limit(const FilterVariant &conditions, bool &ok)
    {
        const auto parsed = SqlComposition::limit(conditions);
        auto values = parsed.values;
        if (!parsed.valid) {
            ok = false;
            return {};
        }
        if (values.empty()) {
            return {};
        }

        if (parsed.comma && (mariaDB() || (!postgreSQL() && parsed.scalar)) && values.size() == 2) {
            std::swap(values[0], values[1]);
        }

        const auto renderValue = [this, &ok](const DbVariant &value) {
            const auto numeric = limitValue(value);
            // LIMIT strings have always accepted raw SQL expressions. Bind
            // numeric values, but do not turn e.g. "1 + 2" into a string value.
            return numeric.typeName() == "string" ? value.toString() : bind(numeric, ok);
        };
        std::string result = " LIMIT " + renderValue(values[0]);
        if (!ok) return {};
        if (values.size() >= 2) {
            result.append(" OFFSET " + renderValue(values[1]));
            if (!ok) return {};
        }
        return result.append(" ");
    }

public:
    ParameterizedBuilder(AbstractLazy::ParameterDialect dialect, ParameterizedQuery &query, bool bulkMode)
        : mDialect(dialect), mQuery(query), mBulkMode(bulkMode)
    {
    }

    std::string value(const DbVariant &input, bool &ok)
    {
        return operand(input, false, ok);
    }

    std::string where(const WhereFilter &filterValue, bool &ok, const std::string &leading = " WHERE ")
    {
        return filter(filterValue, leading, ok);
    }

    std::string whereAliased(const WhereFilter &filterValue, const std::string &alias,
                             bool &ok, const std::string &leading = " WHERE ")
    {
        mConditionAlias = alias;
        const std::string result = filter(filterValue, leading, ok);
        mConditionAlias.clear();
        return result;
    }

    std::string having(const HavingFilter &filterValue, bool &ok)
    {
        return filter(filterValue, " HAVING ", ok);
    }

    std::string pagination(const FilterVariant &conditions, bool &ok)
    {
        return limit(conditions, ok);
    }

    std::string insertValues(const std::map<DbVariant, DbVariant> &properties, bool skipUpdates,
                             bool &ok, std::vector<std::string> *columns = nullptr)
    {
        std::vector<std::string> placeholders;
        for (const auto &[key, value] : properties) {
            if (skipUpdates && key.isUpdate()) {
                continue;
            }
            if (columns != nullptr) {
                const std::string col = quote(key, false, false, false, &ok);
                if (!ok) return {};
                columns->push_back(col);
            }
            const std::string bound = operand(value, false, ok);
            if (!ok) return {};
            placeholders.push_back(bound);
        }
        return "(" + join(placeholders, ",") + ")";
    }

    std::string updates(const std::map<DbVariant, DbVariant> &properties, bool onlyMarked, bool &ok)
    {
        std::vector<std::string> assignments;
        for (const auto &[key, value] : properties) {
            if (onlyMarked && !key.isUpdate()) {
                continue;
            }
            const std::string col = onlyMarked
                ? SqlComposition::quoteUpdateIdentifier(key, compDialect(), false, &ok)
                : quote(key, false, false, false, &ok);
            if (!ok) return {};
            const std::string bound = operand(value, false, ok);
            if (!ok) return {};
            assignments.push_back(col + "=" + bound);
        }
        return join(assignments, ",");
    }

    std::string identifiers(const std::map<DbVariant, DbVariant> &properties, bool &ok)
    {
        std::vector<std::string> columns;
        for (const auto &[key, value] : properties) {
            (void)value;
            const std::string col = quote(key, true, true, false, &ok);
            if (!ok) return {};
            columns.push_back(col);
        }
        return join(columns, ",");
    }

    std::string conflictKeys(const std::vector<std::string> &keys, bool &ok)
    {
        std::vector<std::string> columns;
        for (const auto &key : keys) {
            const std::string col = quote(DbVariant(key), false, false, false, &ok);
            if (!ok) return {};
            columns.push_back(col);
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
    bool ok = true;
    const auto appendFilters = [&]() -> bool {
        SqlComposition::append(result.sql, getFilter().groupByString());
        SqlComposition::append(result.sql, builder.having(mHavingFilter, ok));
        if (!ok) return false;
        SqlComposition::append(result.sql, getFilter().orderByString());
        SqlComposition::append(result.sql, builder.pagination(getFilter().limitConditions(), ok));
        return ok;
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
        result.sql.append(mTableName + " (");
        const std::string values = builder.insertValues(mProperties, false, ok, &columns);
        if (!ok) return {};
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
        result.sql = "INSERT INTO " + mTableName + " (";
        const std::string values = builder.insertValues(mProperties, true, ok, &columns);
        if (!ok) return {};
        result.sql.append(join(columns, ",") + ") VALUES " + values + " ");
        const bool conflictSyntax = postgreSQL || sqlite;
        const std::string updates = (mariaDB || !mUniqueKeys.empty()) ? builder.updates(mProperties, true, ok) : "";
        if (!ok) return {};
        if (!updates.empty() && (conflictSyntax ? !mUniqueKeys.empty() : true)) {
            result.sql.append(conflictSyntax ? "ON CONFLICT (" : "ON DUPLICATE KEY UPDATE ");
            if (conflictSyntax) {
                const std::string keys = builder.conflictKeys(mUniqueKeys, ok);
                if (!ok) return {};
                result.sql.append(keys + ") DO UPDATE SET ");
            }
            result.sql.append(updates);
        }
        result.sql.append(";");
        return result;
    }
    case BULK_INSERT: {
        if (!bulkInsertRowsValid()) {
            return {};
        }

        const auto &firstRow = mBatchProperties.front();
        std::vector<std::string> columns;
        std::vector<std::string> columnNames;
        for (const auto &[key, value] : firstRow) {
            (void)value;
            const std::string quotedCol = SqlComposition::quoteIdentifier(
                key, postgreSQL ? SqlComposition::Dialect::PostgreSQL :
                     mariaDB ? SqlComposition::Dialect::MariaDB : SqlComposition::Dialect::SQLite,
                false, false, false, &ok);
            if (!ok) return {};
            columns.push_back(quotedCol);
            columnNames.push_back(key.toString());
        }

        std::vector<std::string> rows;
        for (const auto &row : mBatchProperties) {
            if (row.size() != firstRow.size()) {
                return {};
            }
            auto column = columnNames.begin();
            std::vector<std::string> placeholders;
            for (const auto &[key, value] : row) {
                if (column == columnNames.end() || key.toString() != *column) {
                    return {};
                }
                ++column;
                const std::string bound = builder.value(value, ok);
                if (!ok) return {};
                placeholders.push_back(bound);
            }
            rows.push_back("(" + join(placeholders, ",") + ")");
        }

        result.sql = "INSERT INTO " + mTableName + " (" + join(columns, ",") + ") VALUES " +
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
            return SqlComposition::quoteIdentifier(
                identifier, postgreSQL ? SqlComposition::Dialect::PostgreSQL :
                            mariaDB ? SqlComposition::Dialect::MariaDB : SqlComposition::Dialect::SQLite,
                false, false, false, &ok);
        };
        const std::string quotedStaging = quoteIdentifier(DbVariant(bulkUpdateStagingName()));
        const std::string quotedPrimaryKey = quoteIdentifier(DbVariant(mPrimaryKey));
        if (!ok) return {};

        std::vector<std::string> quotedColumns;
        for (const auto &column : columns) {
            quotedColumns.push_back(quoteIdentifier(column));
            if (!ok) return {};
        }

        // Batch values are bound row-major; the WHERE filter values follow.
        std::vector<std::string> rows;
        for (const auto &row : mBatchProperties) {
            std::vector<std::string> placeholders;
            for (const auto &[key, value] : row) {
                (void)key;
                const std::string bound = builder.value(value, ok);
                if (!ok) return {};
                placeholders.push_back(bound);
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
            sql.append(builder.whereAliased(mWhereFilter, "t", ok, " AND "));
            if (!ok) return {};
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
            sql.append(builder.whereAliased(mWhereFilter, "t", ok));
            if (!ok) return {};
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
            sql.append(mWhereFilter.empty() ? " " : builder.where(mWhereFilter, ok, " AND "));
            if (!ok) return {};
            SqlComposition::append(sql, " ;");
        }

        sql.append(" " + dropSql);

        result.sql = sql;
        return result;
    }
    case SELECT:
    case SELECT_DISTINCT: {
        result.sql = mQueryType == SELECT_DISTINCT ? "SELECT DISTINCT " : "SELECT ";
        result.sql.append(builder.identifiers(mProperties, ok));
        if (!ok) return {};
        if (!mCounts.empty()) {
            const auto countList = count_queries();
            if (countList.size() != mCounts.size()) return {};
            std::vector<std::string> counts(countList.begin(), countList.end());
            if (!mProperties.empty()) {
                result.sql.append(",");
            }
            result.sql.append(join(counts, ","));
        }
        result.sql.append(" FROM " + mTableName);
        result.sql.append(builder.where(mWhereFilter, ok));
        if (!ok || !appendFilters()) return {};
        result.sql.append(";");
        return result;
    }
    case UPDATE:
        result.sql = "UPDATE " + mTableName + " SET " + builder.updates(mProperties, false, ok) + " ";
        if (!ok) return {};
        SqlComposition::append(result.sql, builder.where(mWhereFilter, ok));
        if (!ok) return {};
        SqlComposition::append(result.sql, getFilter().orderByString());
        SqlComposition::append(result.sql, builder.pagination(getFilter().limitConditions(), ok));
        if (!ok) return {};
        result.sql.append(";");
        return result;
    case DELETE:
        result.sql = "DELETE FROM " + mTableName + " ";
        SqlComposition::append(result.sql, builder.where(mWhereFilter, ok));
        if (!ok) return {};
        SqlComposition::append(result.sql, getFilter().orderByString());
        SqlComposition::append(result.sql, builder.pagination(getFilter().limitConditions(), ok));
        if (!ok) return {};
        SqlComposition::append(result.sql, " ;");
        return result;
    case CONTAINS:
        result.sql = "SELECT CASE WHEN COUNT(*) > 0 THEN TRUE ELSE FALSE END AS \"contains\" FROM " + mTableName;
        result.sql.append(builder.where(mWhereFilter, ok));
        if (!ok) return {};
        result.sql.append(";");
        return result;
    case COUNT:
        result.sql = "SELECT COUNT(*) AS \"count\" FROM " + mTableName;
        result.sql.append(builder.where(mWhereFilter, ok));
        if (!ok) return {};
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
        const RawQuery::ScanResult scanResult = RawQuery::scan(mTableName, rawDialect);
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
        result.sql = mTableName;
        result.params.reserve(resolved.size());
        for (const auto &entry : resolved) {
            if (entry.value.isList()) {
                return {};
            }
            result.params.push_back(entry.value);
        }
        return result;
    }
    default:
        return {};
    }
}

}
