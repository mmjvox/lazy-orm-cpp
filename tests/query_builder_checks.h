#ifndef LAZYORM_QUERY_BUILDER_CHECKS_H
#define LAZYORM_QUERY_BUILDER_CHECKS_H

#include "DbList.h"
#include "LazyOrm.h"
#include <catch2/catch_all.hpp>
#include <algorithm>
#include <type_traits>

namespace QueryBuilderChecks {
using LazyOrm::AbstractLazy;
using LazyOrm::DbList;
using LazyOrm::DbVariant;
using LazyOrm::FilterVariant;
using LazyOrm::HavingFilter;
using LazyOrm::WhereFilter;
using LazyOrm::COUNT;
using LazyOrm::DELETE;
using LazyOrm::GROUPBY;
using LazyOrm::LIMIT;
using LazyOrm::ORDERBY;
using LazyOrm::ORDERBY_ASC;
using LazyOrm::ORDERBY_DESC;
using LazyOrm::SELECT;
using LazyOrm::UPDATE;
using LazyOrm::WHERE;
inline constexpr auto HAVING = LazyOrm::Having::HAVING;

inline std::string dialectSql(std::string sql, bool postgre, bool parameters = false)
{
    if (postgre) {
        std::replace(sql.begin(), sql.end(), '`', '"');
        if (parameters) {
            size_t index = 0, position = 0;
            while ((position = sql.find('?', position)) != std::string::npos) {
                const auto placeholder = "$" + std::to_string(++index);
                sql.replace(position, 1, placeholder);
                position += placeholder.size();
            }
        }
    }
    return sql;
}

template<class Lazy>
void requireQuery(const Lazy &query, bool postgre, const std::string &regular,
                  const std::string &parameterized, const std::vector<DbVariant> &values)
{
    REQUIRE(query.queryString() == dialectSql(regular, postgre));
    REQUIRE(query.query_with_trim_consecutive_spaces() == query.queryString());
    const auto bound = query.buildParameterized();
    REQUIRE(bound.sql == dialectSql(parameterized, postgre, true));
    REQUIRE(bound.params.size() == values.size());
    for (size_t i = 0; i < values.size(); ++i) {
        CAPTURE(i);
        REQUIRE(bound.params[i].typeName() == values[i].typeName());
        REQUIRE(bound.params[i].toString() == values[i].toString());
    }
}

template<class Lazy>
Lazy select()
{
    Lazy query;
    query[SELECT] = "items";
    query << "id";
    return query;
}

template<class Lazy>
void simpleConditions(bool postgre)
{
    auto query = select<Lazy>();
    query[WHERE] = {{"a", 1}};
    requireQuery(query, postgre, "SELECT `id` FROM items WHERE (`a` = '1') ;",
                 "SELECT `id` FROM items WHERE (`a` = ?) ;", {1});
    for (const std::string operation : {"AND", "OR"}) {
        auto multiple = select<Lazy>();
        multiple[WHERE] = WhereFilter(std::vector<WhereFilter>{
            WhereFilter(std::vector<DbVariant>{"a", 1}), WhereFilter(operation),
            WhereFilter(std::vector<DbVariant>{"b", 2}), WhereFilter(operation),
            WhereFilter(std::vector<DbVariant>{"c", 3})});
        requireQuery(multiple, postgre,
            "SELECT `id` FROM items WHERE ((`a` = '1') " + operation + " (`b` = '2') " + operation + " (`c` = '3')) ;",
            "SELECT `id` FROM items WHERE ((`a` = ?) " + operation + " (`b` = ?) " + operation + " (`c` = ?)) ;",
            {1, 2, 3});
    }
}

template<class Lazy>
void nestedConditions(bool postgre)
{
    auto query = select<Lazy>();
    query[WHERE] = {
        {{"a", 1}, {"OR"}, {"b", 2}}, {"AND"},
        {{{"c", 3}, {"AND NOT"}, {"d", 4}}, {"OR NOT"}, {"e", 5}}
    };
    requireQuery(query, postgre,
        "SELECT `id` FROM items WHERE (((`a` = '1') OR (`b` = '2')) AND (((`c` = '3') AND NOT (`d` = '4')) OR NOT (`e` = '5'))) ;",
        "SELECT `id` FROM items WHERE (((`a` = ?) OR (`b` = ?)) AND (((`c` = ?) AND NOT (`d` = ?)) OR NOT (`e` = ?))) ;",
        {1, 2, 3, 4, 5});

    auto negated = select<Lazy>();
    negated[WHERE] = {{"NOT"}, {{"a", 1}, {"OR"}, {"b", 2}}};
    requireQuery(negated, postgre,
        "SELECT `id` FROM items WHERE (NOT ((`a` = '1') OR (`b` = '2'))) ;",
        "SELECT `id` FROM items WHERE (NOT ((`a` = ?) OR (`b` = ?))) ;", {1, 2});

    auto splitNot = select<Lazy>();
    splitNot[WHERE] = {{"a", 1}, {"AND"}, {"NOT"}, {"b", 2}};
    requireQuery(splitNot, postgre,
        "SELECT `id` FROM items WHERE ((`a` = '1') AND NOT (`b` = '2')) ;",
        "SELECT `id` FROM items WHERE ((`a` = ?) AND NOT (`b` = ?)) ;", {1, 2});
}

template<class Lazy>
void logicalTokenParsing(bool postgre)
{
    for (const std::string raw : {
        "OR 1=1",
        "AND some_column = 1",
        "or 1=1",
        "aNd some_column = 1",
        "oR another_column = 2"
    }) {
        auto query = select<Lazy>();
        query.setNestedWhere(WhereFilter(raw));
        requireQuery(query, postgre,
            "SELECT `id` FROM items WHERE " + raw + " ;",
            "SELECT `id` FROM items WHERE " + raw + " ;", {});
    }

    auto query = select<Lazy>();
    query.setNestedWhere(WhereFilter(std::vector<WhereFilter>{
        WhereFilter(std::vector<DbVariant>{"a", 1}),
        WhereFilter(std::string("  aNd  ")),
        WhereFilter(std::vector<DbVariant>{"b", 2}),
        WhereFilter(std::string("\t oR \n")),
        WhereFilter(std::vector<DbVariant>{"c", 3}),
        WhereFilter(std::string(" nOt ")),
        WhereFilter(std::vector<DbVariant>{"d", 4}),
        WhereFilter(std::string(" AnD NoT ")),
        WhereFilter(std::vector<DbVariant>{"e", 5}),
        WhereFilter(std::string(" oR NoT ")),
        WhereFilter(std::vector<DbVariant>{"f", 6})
    }));
    requireQuery(query, postgre,
        "SELECT `id` FROM items WHERE ((`a` = '1') AND (`b` = '2') OR (`c` = '3') AND NOT (`d` = '4') AND NOT (`e` = '5') OR NOT (`f` = '6')) ;",
        "SELECT `id` FROM items WHERE ((`a` = ?) AND (`b` = ?) OR (`c` = ?) AND NOT (`d` = ?) AND NOT (`e` = ?) OR NOT (`f` = ?)) ;",
        {1, 2, 3, 4, 5, 6});
}

template<class Lazy>
void appendConditions(bool postgre)
{
    WhereFilter filter(std::vector<DbVariant>{"a", 1});
    filter.append({"OR"});
    filter.append({"b", 2});
    filter.append({"AND NOT"});
    filter.append({"c", 3});
    auto query = select<Lazy>();
    query.setNestedWhere(filter);
    requireQuery(query, postgre,
        "SELECT `id` FROM items WHERE ((`a` = '1') OR (`b` = '2') AND NOT (`c` = '3')) ;",
        "SELECT `id` FROM items WHERE ((`a` = ?) OR (`b` = ?) AND NOT (`c` = ?)) ;", {1, 2, 3});
    REQUIRE(filter.toString() == " WHERE (`a` = '1') OR (`b` = '2') AND NOT (`c` = '3') ");

    WhereFilter mixed;
    mixed.append({std::vector<DbVariant>{"a", 1}, DbVariant("OR"),
                  std::vector<DbVariant>{"b", 2}, DbVariant("AND NOT"),
                  std::vector<DbVariant>{"c", 3}});
    auto other = select<Lazy>();
    other.setNestedWhere(mixed);
    REQUIRE(other.queryString() == query.queryString());
    REQUIRE(other.buildParameterized().sql == query.buildParameterized().sql);
    REQUIRE(other.buildParameterized().params.size() == 3);

    auto independent = select<Lazy>();
    independent[WHERE] = {{"a", 1}};
    independent[WHERE] = {{"b", 2}};
    requireQuery(independent, postgre,
        "SELECT `id` FROM items WHERE (`a` = '1') AND (`b` = '2') ;",
        "SELECT `id` FROM items WHERE (`a` = ?) AND (`b` = ?) ;", {1, 2});
    const auto before = independent.queryString();
    independent[WHERE] = WhereFilter{};
    REQUIRE(independent.queryString() == before); // Assignment remains append-like.
}

template<class Lazy>
void emptyConditions(bool postgre)
{
    const WhereFilter empty(std::vector<WhereFilter>{WhereFilter{}, WhereFilter{}});
    REQUIRE(empty.empty());
    REQUIRE(empty.toString() == "");
    auto query = select<Lazy>();
    query.setNestedWhere(empty);
    requireQuery(query, postgre, "SELECT `id` FROM items;", "SELECT `id` FROM items;", {});
    query[WHERE] = {empty, {"AND"}, {"a", 1}, {"OR"}, empty};
    requireQuery(query, postgre, "SELECT `id` FROM items WHERE (`a` = '1') ;",
                 "SELECT `id` FROM items WHERE (`a` = ?) ;", {1});

    WhereFilter filter{{"old", 7}};
    const std::vector<WhereFilter> replacement{WhereFilter{{"a", 1}}, WhereFilter{"OR"}, WhereFilter{{"b", 2}}};
    filter.setWhereFilterVector(replacement);
    REQUIRE(filter.toString() == " WHERE (`a` = '1') OR (`b` = '2') ");
    filter.setWhereFilterVector(replacement); // Must not invoke append-like element assignment.
    REQUIRE(filter.toString() == " WHERE (`a` = '1') OR (`b` = '2') ");
    filter.setWhereFilterVector({});
    REQUIRE(filter.empty());
}

template<class Lazy>
void nullConditions(bool postgre)
{
    auto query = select<Lazy>();
    query[WHERE] = {
        {"a", std::monostate{}}, {"OR"}, {"b", "NULL"}, {"AND"},
        {"c", "IS NOT", "NULL"}, {"AND"}, {"d", ""}, {"AND"},
        {"e", "NULL text"}, {"AND"}, {"f", "=", std::monostate{}}, {"AND"}, {"g", "NOT"}
    };
    requireQuery(query, postgre,
        "SELECT `id` FROM items WHERE ((`a` IS NULL) OR (`b` IS NULL) AND (`c` IS NOT NULL) AND (`d` = '') AND (`e` = 'NULL text') AND (`f` = NULL) AND (`g` = 'NOT')) ;",
        "SELECT `id` FROM items WHERE ((`a` IS NULL) OR (`b` IS NULL) AND (`c` IS NOT NULL) AND (`d` = ?) AND (`e` = ?) AND (`f` = ?) AND (`g` = ?)) ;",
        {"", "NULL text", std::monostate{}, "NOT"});

    auto list = select<Lazy>();
    list[WHERE] = {{"a", "IN", DbList({1, std::monostate{}, "x"})}};
    requireQuery(list, postgre,
        "SELECT `id` FROM items WHERE (`a` IN (1,NULL,'x')) ;",
        "SELECT `id` FROM items WHERE (`a` IN (?,?,?)) ;", {1, std::monostate{}, "x"});
}

template<class Lazy>
void havingConditions(bool postgre)
{
    auto query = select<Lazy>();
    query[WHERE] = {{"active", true}};
    query[GROUPBY] = FilterVariant(std::vector<DbVariant>{"id", "kind"});
    query[HAVING] = {
        {{"[func]COUNT(*)", ">", 2}, {"OR"}, {"[func]SUM(score)", "BETWEEN", 3, "AND", 9}},
        {"AND NOT"}, {"kind", "hidden"}
    };
    query[ORDERBY_DESC] = "id";
    query[LIMIT] = 4;
    requireQuery(query, postgre,
        "SELECT `id` FROM items WHERE (`active` = true) GROUP BY `id`,`kind` HAVING (((COUNT(*) > '2') OR (SUM(score) BETWEEN '3' AND '9')) AND NOT (`kind` = 'hidden')) ORDER BY `id` DESC LIMIT 4 ;",
        "SELECT `id` FROM items WHERE (`active` = ?) GROUP BY `id`,`kind` HAVING (((COUNT(*) > ?) OR (SUM(score) BETWEEN ? AND ?)) AND NOT (`kind` = ?)) ORDER BY `id` DESC LIMIT ? ;",
        {true, 2, 3, 9, "hidden", 4});
}

// HAVING needs its own integration checks: its virtual clause prefix, setter,
// PostgreSQL conversion and position in SELECT are not tested by WHERE alone.
template<class Lazy>
void simpleHaving(bool postgre)
{
    auto query = select<Lazy>();
    query[GROUPBY] = "id";
    query[HAVING] = {{"kind", "public"}};
    requireQuery(query, postgre,
        "SELECT `id` FROM items GROUP BY `id` HAVING (`kind` = 'public') ;",
        "SELECT `id` FROM items GROUP BY `id` HAVING (`kind` = ?) ;", {"public"});

    query[HAVING].setWhereFilterVector({});
    query.setNestedHaving(HavingFilter(std::vector<DbVariant>{"[func]COUNT(*)", ">", 2}));
    query.enableDistinctSelect();
    requireQuery(query, postgre,
        "SELECT DISTINCT `id` FROM items GROUP BY `id` HAVING (COUNT(*) > '2') ;",
        "SELECT DISTINCT `id` FROM items GROUP BY `id` HAVING (COUNT(*) > ?) ;", {2});
}

template<class Lazy>
void nestedHaving(bool postgre)
{
    auto query = select<Lazy>();
    query[GROUPBY] = "id";
    query[HAVING] = {
        {{"[func]COUNT(*)", ">", 2}, {" oR "}, {"kind", "open"}},
        {" aNd "}, {" nOt "},
        {{"[func]SUM(score)", ">", 7}, {"OR NOT"}, {"[func]LOWER(kind)", "NOT"}},
        {"AND NOT"}, {"hidden", true}
    };
    requireQuery(query, postgre,
        "SELECT `id` FROM items GROUP BY `id` HAVING (((COUNT(*) > '2') OR (`kind` = 'open')) AND NOT ((SUM(score) > '7') OR NOT (LOWER(kind) = 'NOT')) AND NOT (`hidden` = true)) ;",
        "SELECT `id` FROM items GROUP BY `id` HAVING (((COUNT(*) > ?) OR (`kind` = ?)) AND NOT ((SUM(score) > ?) OR NOT (LOWER(kind) = ?)) AND NOT (`hidden` = ?)) ;",
        {2, "open", 7, "NOT", true});
}

template<class Lazy>
void havingValues(bool postgre)
{
    auto query = select<Lazy>();
    query[WHERE] = {{"tenant", 8}};
    query[GROUPBY] = "id";
    query[HAVING] = {
        {"a", std::monostate{}}, {"b", "NULL"},
        {"c", "IS", std::monostate{}}, {"d", "IS NOT", "nUlL"},
        {"e", ""}, {"f", "NULL text"}, {"g", "NOT"}, {"h", "=", std::monostate{}},
        {"[func]SUM(score)", "BETWEEN", 3, "AND", 9},
        {"kind", "IN", DbList({1, std::monostate{}, "x", "NULL", "NULL text", "NOT"})},
        {"kind", "NOT IN", DbList({2, "y"})}, {"flag", "true"}
    };
    query[ORDERBY_DESC] = "id";
    query[LIMIT] = FilterVariant(std::vector<DbVariant>{4, 1});
    requireQuery(query, postgre,
        "SELECT `id` FROM items WHERE (`tenant` = '8') GROUP BY `id` HAVING ((`a` IS NULL) AND (`b` IS NULL) AND (`c` IS NULL) AND (`d` IS NOT NULL) AND (`e` = '') AND (`f` = 'NULL text') AND (`g` = 'NOT') AND (`h` = NULL) AND (SUM(score) BETWEEN '3' AND '9') AND (`kind` IN (1,NULL,'x',NULL,'NULL text','NOT')) AND (`kind` NOT IN (2,'y')) AND (`flag` = true)) ORDER BY `id` DESC LIMIT 4 OFFSET 1 ;",
        "SELECT `id` FROM items WHERE (`tenant` = ?) GROUP BY `id` HAVING ((`a` IS NULL) AND (`b` IS NULL) AND (`c` IS NULL) AND (`d` IS NOT NULL) AND (`e` = ?) AND (`f` = ?) AND (`g` = ?) AND (`h` = ?) AND (SUM(score) BETWEEN ? AND ?) AND (`kind` IN (?,?,?,?,?,?)) AND (`kind` NOT IN (?,?)) AND (`flag` = ?)) ORDER BY `id` DESC LIMIT ? OFFSET ? ;",
        {8, "", "NULL text", "NOT", std::monostate{}, 3, 9, 1, std::monostate{}, "x",
         std::monostate{}, "NULL text", "NOT", 2, "y", true, 4, 1});
}

template<class Lazy>
void havingMutation(bool postgre)
{
    auto query = select<Lazy>();
    const HavingFilter source{{"[func]COUNT(*)", ">", 2}};
    query.setNestedHaving(source);
    query.setNestedHaving(source); // The setter deliberately appends even equal operands.
    query[HAVING].append({"OR"});
    query[HAVING].append(std::vector<DbVariant>{"kind", "open"});
    requireQuery(query, postgre,
        "SELECT `id` FROM items HAVING (COUNT(*) > '2') AND (COUNT(*) > '2') OR (`kind` = 'open') ;",
        "SELECT `id` FROM items HAVING (COUNT(*) > ?) AND (COUNT(*) > ?) OR (`kind` = ?) ;", {2, 2, "open"});
    const auto before = query.queryString();
    query.setNestedHaving(HavingFilter{});
    query[HAVING] = HavingFilter{};
    REQUIRE(query.queryString() == before);

    auto snapshot = query.havingFilter();
    auto copy = query;
    const std::vector<WhereFilter> replacement{WhereFilter{{"kind", "new"}}};
    query[HAVING].setWhereFilterVector(replacement);
    query[HAVING].setWhereFilterVector(replacement);
    requireQuery(query, postgre, "SELECT `id` FROM items HAVING (`kind` = 'new') ;",
                 "SELECT `id` FROM items HAVING (`kind` = ?) ;", {"new"});
    REQUIRE(copy.queryString() == before);
    REQUIRE(snapshot == copy.havingFilter());
    snapshot.append({"other", 7});
    REQUIRE_FALSE(snapshot == copy.havingFilter());
    query[HAVING].setWhereFilterVector({});
    REQUIRE(query.havingFilter().empty());
    requireQuery(query, postgre, "SELECT `id` FROM items;", "SELECT `id` FROM items;", {});
    query[HAVING].append({"kind", "reused"});
    requireQuery(query, postgre, "SELECT `id` FROM items HAVING `kind` = 'reused' ;",
                 "SELECT `id` FROM items HAVING `kind` = ? ;", {"reused"});

    for (const auto type : {UPDATE, DELETE}) {
        copy.setQueryType(type);
        if (type == UPDATE) copy["value"] = 1;
        REQUIRE(copy.queryString().empty());
        REQUIRE(copy.buildParameterized().sql.empty());
        REQUIRE(copy.buildParameterized().params.empty());
        copy[HAVING].setWhereFilterVector({});
        REQUIRE_FALSE(copy.queryString().empty());
        REQUIRE_FALSE(copy.buildParameterized().sql.empty());
        copy = query;
    }
}

template<class Lazy>
void rawHaving(bool postgre)
{
    for (const std::string raw : {"OR 1=1", "AND some_column = 1", "oRdered = 1",
                                  "COUNT(*) > 2 /* keep    spaces */"}) {
        auto query = select<Lazy>();
        query.setNestedHaving(HavingFilter(DbVariant(raw)));
        requireQuery(query, postgre, "SELECT `id` FROM items HAVING " + raw + " ;",
                     "SELECT `id` FROM items HAVING " + raw + " ;", {});
    }
    auto query = select<Lazy>();
    query[HAVING] = {{"[func]COUNT(*)", ">", "[no']SUM(score)"}, {"AND"}, {"kind", "open"}};
    requireQuery(query, postgre,
        "SELECT `id` FROM items HAVING ((COUNT(*) > SUM(score)) AND (`kind` = 'open')) ;",
        "SELECT `id` FROM items HAVING ((COUNT(*) > SUM(score)) AND (`kind` = ?)) ;", {"open"});
}

// These are shared traversal regressions, not a second copy of the WHERE suite.
template<class Lazy>
void emptyConditionRegression(bool postgre)
{
    for (const bool having : {false, true}) {
        auto query = select<Lazy>();
        auto &filter = having ? static_cast<WhereFilter &>(query[HAVING]) : query[WHERE];
        filter.setWhereFilterVector({WhereFilter{}, WhereFilter(std::string(" \t\r\n")),
                                    WhereFilter(std::vector<WhereFilter>{WhereFilter{}})});
        REQUIRE(filter.empty());
        REQUIRE(filter.toString().empty());
        requireQuery(query, postgre, "SELECT `id` FROM items;", "SELECT `id` FROM items;", {});
        filter.append({"a", 1});
        const std::string clause = having ? " HAVING " : " WHERE ";
        requireQuery(query, postgre, "SELECT `id` FROM items" + clause + "(`a` = '1') ;",
                     "SELECT `id` FROM items" + clause + "(`a` = ?) ;", {1});
    }
}

template<class Lazy>
void logicalConditionRegression(bool postgre)
{
    for (const bool having : {false, true}) {
        const std::string prefix = std::string("SELECT `id` FROM items") + (having ? " HAVING " : " WHERE ");
        for (const bool append : {false, true}) {
            auto query = select<Lazy>();
            auto &filter = having ? static_cast<WhereFilter &>(query[HAVING]) : query[WHERE];
            const std::vector<std::vector<DbVariant>> entries{
                {"NOT"}, {"NOT"}, {"a", 1}, {" aNd\t NoT "}, {"b", 2},
                {" oR ", " nOt "}, {"NOT"}, {"c", 3}};
            WhereFilter group;
            if (append) {
                for (const auto &entry : entries) group.append(entry);
            } else {
                std::vector<WhereFilter> children;
                for (const auto &entry : entries) children.emplace_back(entry);
                group.setWhereFilterVector(children);
            }
            filter = group;
            requireQuery(query, postgre,
                prefix + "(NOT NOT (`a` = '1') AND NOT (`b` = '2') OR NOT NOT (`c` = '3')) ;",
                prefix + "(NOT NOT (`a` = ?) AND NOT (`b` = ?) OR NOT NOT (`c` = ?)) ;", {1, 2, 3});
        }

        auto query = select<Lazy>();
        auto &filter = having ? static_cast<WhereFilter &>(query[HAVING]) : query[WHERE];
        filter = WhereFilter{{"OR"}, {"a", 1}, {"AND"}, {"OR"}, {"b", 2}, {"AND"}};
        requireQuery(query, postgre, prefix + "((`a` = '1') OR (`b` = '2')) ;",
                     prefix + "((`a` = ?) OR (`b` = ?)) ;", {1, 2});
        filter.setWhereFilterVector({WhereFilter(std::string("AND")), WhereFilter(std::string("NOT")), WhereFilter{}});
        REQUIRE_FALSE(filter.empty());
        REQUIRE(query.queryString().empty());
        REQUIRE(query.buildParameterized().sql.empty());
        REQUIRE(query.buildParameterized().params.empty());
    }
}

template<class Lazy>
void rawConditionGrouping(bool postgre)
{
    for (const bool having : {false, true}) {
        auto query = select<Lazy>();
        auto &filter = having ? static_cast<WhereFilter &>(query[HAVING]) : query[WHERE];
        const std::string prefix = std::string("SELECT `id` FROM items") + (having ? " HAVING " : " WHERE ");
        filter = WhereFilter(std::vector<WhereFilter>{WhereFilter(std::string("x = 1 OR y = 2")),
                            WhereFilter(std::string("AND")), WhereFilter{{"z", 3}}});
        requireQuery(query, postgre,
            prefix + "((x = 1 OR y = 2) AND (`z` = '3')) ;",
            prefix + "((x = 1 OR y = 2) AND (`z` = ?)) ;", {3});
        filter.setWhereFilterVector({});
        filter = WhereFilter(std::vector<WhereFilter>{WhereFilter(std::string("NOT")),
                            WhereFilter(std::string("x = 1 OR y = 2 /* keep    spaces */"))});
        requireQuery(query, postgre,
            prefix + "(NOT (x = 1 OR y = 2 /* keep    spaces */)) ;",
            prefix + "(NOT (x = 1 OR y = 2 /* keep    spaces */)) ;", {});
    }
}

template<class Lazy>
void bulkConditionRegression(bool postgre, bool maria)
{
    Lazy query;
    query[LazyOrm::BULK_UPDATE] = "items";
    query.setPrimaryKey("id");
    query.setProperties(std::list<std::map<DbVariant, DbVariant>>{{{"id", 1}, {"value", "NULL"}}});
    query[WHERE].append(std::vector<DbVariant>{"a", std::monostate{}});
    query[WHERE].append(std::vector<DbVariant>{"b", "IS NOT", std::monostate{}});
    query[WHERE].append(std::vector<DbVariant>{"c", "IN", DbList({2, std::monostate{}, "x"})});
    query[WHERE].append(std::vector<DbVariant>{"d", "=", "NULL"});
    query[WHERE].append(std::vector<DbVariant>{"e", "true"});
    const std::string alias = postgre || maria ? "t." : "";
    const auto column = [&](const std::string &name) { return alias + dialectSql("`" + name + "`", postgre); };
    const auto placeholder = [&](size_t index) { return postgre ? "$" + std::to_string(index) : "?"; };
    const std::string regular = "((" + column("a") + " IS NULL) AND (" + column("b") + " IS NOT NULL) AND (" +
        column("c") + " IN (2,NULL,'x')) AND (" + column("d") + " = NULL) AND (" + column("e") + " = true))";
    const std::string parameterized = "((" + column("a") + " IS NULL) AND (" + column("b") + " IS NOT NULL) AND (" +
        column("c") + " IN (" + placeholder(3) + "," + placeholder(4) + "," + placeholder(5) + ")) AND (" +
        column("d") + " = " + placeholder(6) + ") AND (" + column("e") + " = " + placeholder(7) + "))";
    REQUIRE(query.queryString().find(regular) != std::string::npos);
    auto bound = query.buildParameterized();
    REQUIRE(bound.sql.find(parameterized) != std::string::npos);
    const std::vector<DbVariant> values{1, "NULL", 2, std::monostate{}, "x", std::monostate{}, true};
    REQUIRE(bound.params.size() == values.size());
    for (size_t i = 0; i < values.size(); ++i) {
        REQUIRE(bound.params[i].typeName() == values[i].typeName());
        REQUIRE(bound.params[i].toString() == values[i].toString());
    }
    // The staging cell keeps its typed string contract; only WHERE uses the
    // ordinary filter NULL/boolean sentinel contract.
    REQUIRE(query.queryString().find("VALUES ('1','NULL')") != std::string::npos);

    query[WHERE].setWhereFilterVector({WhereFilter{}, WhereFilter{{"a", 3}},
        WhereFilter(std::vector<DbVariant>{" oR ", " nOt "}), WhereFilter(std::string("NOT")),
        WhereFilter{}, WhereFilter{{"b", 4}}, WhereFilter(std::string("AND"))});
    REQUIRE(query.queryString().find("((" + column("a") + " = '3') OR NOT NOT (" + column("b") + " = '4'))") != std::string::npos);
    bound = query.buildParameterized();
    REQUIRE(bound.sql.find("((" + column("a") + " = " + placeholder(3) + ") OR NOT NOT (" + column("b") + " = " + placeholder(4) + "))") != std::string::npos);
    REQUIRE(bound.params.size() == 4);
    REQUIRE(bound.params[2].toLongLong() == 3);
    REQUIRE(bound.params[3].toLongLong() == 4);
}

template<class Filter>
void ordering(bool postgre)
{
    Filter filter;
    filter.setFilter(ORDERBY_DESC, FilterVariant(std::vector<DbVariant>{"b", "a[ASC]"}));
    REQUIRE(filter.orderByString() == dialectSql(" ORDER BY `b` DESC,`a` ASC ", postgre));
    filter.setASC();
    REQUIRE(filter.orderByString() == dialectSql(" ORDER BY `b` ASC,`a` ASC ", postgre));
    filter.setDESC();
    REQUIRE(filter.orderByString() == dialectSql(" ORDER BY `b` DESC,`a` ASC ", postgre));
    filter.setDESC(false);
    filter.setFilter(ORDERBY_ASC, {FilterVariant(std::vector<DbVariant>{"x", "y"}), "z"});
    REQUIRE(filter.orderByString() == dialectSql(" ORDER BY `x` ASC,`y` ASC,`z` ASC ", postgre));
    DbVariant extra = "last[DESC]";
    filter.appendFilter(ORDERBY, extra);
    REQUIRE(filter.orderByString() == dialectSql(" ORDER BY `x` ASC,`y` ASC,`z` ASC,`last` DESC ", postgre));
    filter.setFilter({"orderby", FilterVariant(std::vector<DbVariant>{"new", "first"})});
    REQUIRE(filter.orderByString() == dialectSql(" ORDER BY `new`,`first` ", postgre));
    filter.setFilter(ORDERBY, {});
    REQUIRE(filter.orderByString() == "");
    filter.setFilter(ORDERBY, {"", "only", " "});
    REQUIRE(filter.orderByString() == dialectSql(" ORDER BY `only` ", postgre));
    filter.setFilter(ORDERBY, {"[func]COALESCE(name, '[desc]')"});
    REQUIRE(filter.orderByString() == " ORDER BY COALESCE(name, '[desc]') ");
}

template<class Filter>
void grouping(bool postgre)
{
    Filter filter;
    filter.setFilter(GROUPBY, {FilterVariant(std::vector<DbVariant>{"b", "a"}), "c"});
    REQUIRE(filter.groupByString() == dialectSql(" GROUP BY `b`,`a`,`c` ", postgre));
    filter.setFilter(GROUPBY, {"replacement"});
    DbVariant extra = "last";
    filter.appendFilter(GROUPBY, extra);
    REQUIRE(filter.groupByString() == dialectSql(" GROUP BY `replacement`,`last` ", postgre));
    filter.setFilter({"groupby", "new"});
    REQUIRE(filter.groupByString() == dialectSql(" GROUP BY `new` ", postgre));
    filter.setFilter(GROUPBY, {});
    REQUIRE(filter.groupByString() == "");
}

template<class Lazy>
void limits(bool postgre, bool maria)
{
    const std::vector<FilterVariant> single{FilterVariant(DbVariant(7)), FilterVariant(std::vector<DbVariant>{7})};
    for (const auto &input : single) {
        auto query = select<Lazy>();
        query[LIMIT] = input;
        requireQuery(query, postgre, "SELECT `id` FROM items LIMIT 7 ;",
                     "SELECT `id` FROM items LIMIT ? ;", {7});
    }
    auto query = select<Lazy>();
    query[LIMIT] = FilterVariant(std::vector<DbVariant>{7, 3});
    requireQuery(query, postgre, "SELECT `id` FROM items LIMIT 7 OFFSET 3 ;",
                 "SELECT `id` FROM items LIMIT ? OFFSET ? ;", {7, 3});
    query[LIMIT] = " 3 , 7 ";
    requireQuery(query, postgre,
        postgre ? "SELECT `id` FROM items LIMIT 3 OFFSET 7 ;" : "SELECT `id` FROM items LIMIT  3 , 7  ;",
        "SELECT `id` FROM items LIMIT ? OFFSET ? ;", postgre ? std::vector<DbVariant>{3, 7} : std::vector<DbVariant>{7, 3});
    query[LIMIT] = FilterVariant(std::vector<DbVariant>{7, ",", 3});
    requireQuery(query, postgre,
        maria ? "SELECT `id` FROM items LIMIT 7 , 3 ;" : "SELECT `id` FROM items LIMIT 7 OFFSET 3 ;",
        "SELECT `id` FROM items LIMIT ? OFFSET ? ;", maria ? std::vector<DbVariant>{3, 7} : std::vector<DbVariant>{7, 3});
    query[LIMIT] = FilterVariant{};
    requireQuery(query, postgre, "SELECT `id` FROM items;", "SELECT `id` FROM items;", {});
    query[LIMIT] = -1;
    requireQuery(query, postgre, "SELECT `id` FROM items LIMIT -1 ;", "SELECT `id` FROM items LIMIT ? ;", {-1});
    query[LIMIT] = "1 + 2";
    requireQuery(query, postgre, "SELECT `id` FROM items LIMIT 1 + 2 ;", "SELECT `id` FROM items LIMIT 1 + 2 ;", {});
}

template<class Lazy, class Filter>
void invalidLimits(bool postgre)
{
    for (const auto &values : std::vector<std::vector<DbVariant>>{
             {7, ","}, {7, ""}, {"", 7}, {7, 3, 2}, {7, ",", 3, 2}, {7, "bad", 3}}) {
        auto query = select<Lazy>();
        query[LIMIT] = FilterVariant(values);
        REQUIRE(query.queryString() == "");
        REQUIRE(query.buildParameterized().sql == "");
        REQUIRE(query.buildParameterized().params.empty());
    }
    Filter filter;
    filter.setFilter(LIMIT, {7, ""});
    Lazy query = select<Lazy>();
    query.setFilter(filter);
    REQUIRE(query.queryString() == "");
    filter.setFilter(LIMIT, {7});
    DbVariant offset = 3;
    filter.appendFilter(LIMIT, offset);
    query.setFilter(filter);
    requireQuery(query, postgre, "SELECT `id` FROM items LIMIT 7 OFFSET 3 ;", "SELECT `id` FROM items LIMIT ? OFFSET ? ;", {7, 3});
    filter.appendFilter(LIMIT, offset);
    query.setFilter(filter);
    REQUIRE(query.queryString() == "");
    filter.setFilter(LIMIT, {});
    query.setFilter(filter);
    requireQuery(query, postgre, "SELECT `id` FROM items;", "SELECT `id` FROM items;", {});
}

template<class Lazy>
void mutations(bool postgre, bool maria)
{
    for (const auto type : {UPDATE, DELETE}) {
        Lazy query;
        query[type] = "items";
        if (type == UPDATE) query["value"] = "new";
        query[WHERE] = {{"id", 2}};
        requireQuery(query, postgre,
            type == UPDATE ? "UPDATE items SET `value`='new' WHERE (`id` = '2') ;" : "DELETE FROM items WHERE (`id` = '2') ;",
            type == UPDATE ? "UPDATE items SET `value`=? WHERE (`id` = ?) ;" : "DELETE FROM items WHERE (`id` = ?) ;",
            type == UPDATE ? std::vector<DbVariant>{"new", 2} : std::vector<DbVariant>{2});
        auto grouped = query;
        grouped[GROUPBY] = "id";
        REQUIRE(grouped.queryString() == "");
        REQUIRE(grouped.buildParameterized().sql == "");
        REQUIRE(grouped.buildParameterized().params.empty());
        auto having = query;
        having[HAVING] = {{"id", 2}};
        REQUIRE(having.queryString() == "");
        REQUIRE(having.buildParameterized().params.empty());
        query[ORDERBY_DESC] = "id";
        if (postgre || !maria) {
            REQUIRE(query.queryString() == ""); // SQLite ORDER BY requires LIMIT.
        }
        query[LIMIT] = 1;
        if (postgre) {
            REQUIRE(query.queryString() == "");
            REQUIRE(query.buildParameterized().params.empty());
        } else {
            requireQuery(query, false,
                type == UPDATE ? "UPDATE items SET `value`='new' WHERE (`id` = '2') ORDER BY `id` DESC LIMIT 1 ;" : "DELETE FROM items WHERE (`id` = '2') ORDER BY `id` DESC LIMIT 1 ;",
                type == UPDATE ? "UPDATE items SET `value`=? WHERE (`id` = ?) ORDER BY `id` DESC LIMIT ? ;" : "DELETE FROM items WHERE (`id` = ?) ORDER BY `id` DESC LIMIT ? ;",
                type == UPDATE ? std::vector<DbVariant>{"new", 2, 1} : std::vector<DbVariant>{2, 1});
        }
        query[LIMIT] = FilterVariant(std::vector<DbVariant>{1, 2});
        if (maria) {
            REQUIRE(query.queryString() == "");
            REQUIRE(query.buildParameterized().params.empty());
        }
    }
}

template<class Lazy>
void whitespace(bool postgre)
{
    constexpr bool maria = std::is_same_v<Lazy, LazyOrm::MariadbLazy>;
    auto query = select<Lazy>();
    query[WHERE] = {{"text", "hello    O'Brien"}};
    requireQuery(query, postgre,
        maria ? "SELECT `id` FROM items WHERE (`text` = 'hello    O\\'Brien') ;"
              : "SELECT `id` FROM items WHERE (`text` = 'hello    O''Brien') ;",
        "SELECT `id` FROM items WHERE (`text` = ?) ;", {"hello    O'Brien"});
    const std::string raw = postgre
        ? "name = 'hello    world' AND note = 'it''s    fine' AND \"two    words\" = 1 /* keep    comment */ -- keep    line\n"
        : "name = 'hello    world' AND note = 'it''s    fine' AND `two    words` = 1 /* keep    comment */ -- keep    line\n";
    auto fragment = select<Lazy>();
    fragment.setNestedWhere(WhereFilter(raw));
    const std::string expected = dialectSql("SELECT `id` FROM items WHERE ", postgre) + raw + " ;";
    REQUIRE(fragment.queryString() == expected);
    REQUIRE(fragment.query_with_trim_consecutive_spaces() == expected);
    REQUIRE(fragment.buildParameterized().sql == expected);
    REQUIRE(fragment.buildParameterized().params.empty());
}

template<class Lazy>
void state(bool postgre)
{
    auto source = select<Lazy>();
    source[WHERE] = {{{"a", 1}, {"OR"}, {"b", 2}}, {"AND"}, {"c", 3}};
    source[HAVING] = {{"[func]COUNT(*)", ">", 1}};
    source[GROUPBY] = "id";
    source[ORDERBY_DESC] = "id";
    source[LIMIT] = 4;
    source.setPrimaryKey("id");
    source.setUniqueKeys({"id", "kind"});
    source.setCountType({"id"});
    source.setProperties(std::list<std::map<DbVariant, DbVariant>>{{{"id", 1}, {"value", "batch"}}});
    source.enableDistinctSelect();
    const auto expected = source.queryString();
    const auto parameters = source.buildParameterized();
    for (int route = 0; route < 3; ++route) {
        auto destination = select<Lazy>();
        destination[WHERE] = {{"stale", 99}};
        destination[HAVING] = {{"stale", 98}};
        if (route == 0) destination = source;
        if (route == 1) destination = static_cast<const AbstractLazy &>(source);
        if (route == 2) static_cast<AbstractLazy &>(destination) = static_cast<const AbstractLazy &>(source);
        REQUIRE(destination.queryString() == expected);
        REQUIRE(destination.buildParameterized().sql == parameters.sql);
        REQUIRE(destination.buildParameterized().params.size() == parameters.params.size());
        REQUIRE(destination.primaryKey() == "id");
        REQUIRE(destination.uniqueKeys() == std::vector<std::string>{"id", "kind"});
        REQUIRE(destination.batchProperties() == source.batchProperties());
        destination = destination;
        REQUIRE(destination.queryString() == expected);
        destination.enableDistinctSelect(false);
        destination.setTabeName("other");
        destination[WHERE].append({"AND"});
        destination[WHERE].append({"new", 5});
        REQUIRE(source.queryString() == expected);
        destination = Lazy{};
        REQUIRE(destination.whereFilter().empty());
        REQUIRE(destination.havingFilter().empty());
        REQUIRE(destination.properties().empty());
        REQUIRE(destination.batchProperties().empty());
        REQUIRE(destination.uniqueKeys().empty());
        REQUIRE(destination.primaryKey().empty());
        REQUIRE(destination.getFilter().orderConditions().empty());
        REQUIRE(destination.getFilter().groupConditions().empty());
        REQUIRE(destination.getFilter().limitConditions().empty());
    }
    auto distinct = select<Lazy>();
    distinct.enableDistinctSelect();
    requireQuery(distinct, postgre, "SELECT DISTINCT `id` FROM items;", "SELECT DISTINCT `id` FROM items;", {});
    distinct.enableDistinctSelect(false);
    requireQuery(distinct, postgre, "SELECT `id` FROM items;", "SELECT `id` FROM items;", {});
    distinct.setQueryType(COUNT);
    distinct.enableDistinctSelect();
    REQUIRE(distinct.queryType() == COUNT);
    distinct.setQueryType(SELECT);
    requireQuery(distinct, postgre, "SELECT `id` FROM items;", "SELECT `id` FROM items;", {});
}
}
#endif
