#include "JoinMariadb.h"
#include "SqlComposition.h"

namespace LazyOrm {

JoinMariadb::JoinMariadb() {}

std::string JoinMariadb::propertiesToJoinedString(const LazyOrm &lazyOrm) const
{
    const auto table = SqlComposition::mariaIdentifier(lazyOrm.tableName());
    if (table.empty() || DbVariant(lazyOrm.tableName()).trim().empty()) return {};
    const auto tableName = table + ".";
    std::vector<std::string> keys;
    for(const auto &[key, value] : lazyOrm.properties())
    {
        const auto text = key.toString();
        if (key.trim().empty() || SqlComposition::containsNullByte(text)) return {};
        if (text.starts_with("[func]") || text.starts_with("[no']") || text.starts_with("[no`]")) {
            if (DbVariant(key.toCleanString()).trim().empty()) return {};
            bool ok = true;
            const auto quoted = SqlComposition::quoteIdentifier(
                key, SqlComposition::Dialect::MariaDB, false, true, false, &ok);
            if (!ok || quoted.empty()) return {};
            keys.push_back(quoted);
        } else if (DbVariant(text).toLowerString().find(" as ") != std::string::npos ||
                   text.find(" -> ") != std::string::npos) {
            bool ok = true;
            const auto quoted = SqlComposition::quoteIdentifier(
                key, SqlComposition::Dialect::MariaDB, true, false, false, &ok);
            if (!ok || quoted.empty()) return {};
            keys.push_back(tableName + quoted);
        } else if (!text.empty()) {
            const auto identifier = SqlComposition::mariaIdentifier(text, true);
            if (identifier.empty()) {
                return {};
            }
            keys.push_back(text.find('.') == std::string::npos ? tableName + identifier : identifier);
        }
    }
    return string_join(", \n",keys);
}

std::string JoinMariadb::joinedToString(const Joined &joined) const
{
    const auto table = SqlComposition::mariaIdentifier(joined.joinedOne.tableName());
    if (table.empty() || DbVariant(joined.joinedOne.tableName()).trim().empty()) {
        return {};
    }
    if (joined.joinRole != CrossJoin &&
        (DbVariant(joined.primaryColumn).trim().empty() || DbVariant(joined.joinedColumn).trim().empty())) {
        return {};
    }
    const auto condition = joined.joinRole == CrossJoin ? "" : makeCondition(joined);
    if (joined.joinRole != CrossJoin && condition.empty()) {
        return {};
    }
    switch (joined.joinRole) {
    case LeftJoin:
        return "LEFT JOIN " + condition;
    case RightJoin:
        return "RIGHT JOIN " + condition;
    case InnerJoin:
        return "INNER JOIN " + condition;
    case FullJoin:
        return {}; // MariaDB has no native FULL [OUTER] JOIN.
    case CrossJoin:
        return "CROSS JOIN " + table;
    }

    return {};
}

std::string JoinMariadb::queryString() const
{
    std::string queryString = minQueryString();
    if (queryString.empty() || !SqlComposition::limit(mFilter.limitConditions()).valid ||
        (!mWhereFilter.empty() && mWhereFilter.toString().empty()) ||
        (!mHavingFilter.empty() && mHavingFilter.toString().empty())) {
        return {};
    }

    queryString.append(mWhereFilter.toString());
    SqlComposition::append(queryString, mFilter.groupString());
    SqlComposition::append(queryString, mHavingFilter.toString());
    SqlComposition::append(queryString, mFilter.orderbyString());
    SqlComposition::append(queryString, mFilter.limitString());
    queryString.append(";");
    return queryString;
}

std::string JoinMariadb::makeCondition(const Joined &j) const
{
    const auto primaryTable = SqlComposition::mariaIdentifier(primaryOne().tableName());
    const auto joinedTable = SqlComposition::mariaIdentifier(j.joinedOne.tableName());
    if (primaryTable.empty() || DbVariant(primaryOne().tableName()).trim().empty() ||
        SqlComposition::mariaIdentifier(j.primaryColumn).empty() ||
        SqlComposition::mariaIdentifier(j.joinedColumn).empty() ||
        j.primaryColumn == "*" || j.joinedColumn == "*") {
        return {};
    }
    const auto qualify = [](const std::string &table, const std::string &column) {
        return column.find('.') == std::string::npos ? table + "." + SqlComposition::mariaIdentifier(column)
                                                    : SqlComposition::mariaIdentifier(column);
    };
    return  joinedTable +
            " ON " +
            qualify(primaryTable, j.primaryColumn) +
            " = " +
            qualify(joinedTable, j.joinedColumn);
}

}
