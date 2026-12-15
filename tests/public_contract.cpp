#include "query_builder_checks.h"
#include "JoinMariadb.h"
#include "LazyTransaction.h"
#include "Result.h"
#include "TransactionSqlite.h"
#include <concepts>

namespace orm = LazyOrm;
using QueryBuilderChecks::requireQuery;
using Value = orm::DbVariant;
using Row = std::map<Value, Value>;

// Source-level checks for both the existing typed overloads and brace syntax.
static_assert(requires(orm::AbstractLazy &q, const orm::AbstractLazy &view,
                       const std::string &s, const Value &v) {
    q.setProperties({"id", "name"});
    q.setProperties({{"name", "Lee"}});
    q.setProperties({{s, s}});
    q.setProperties({{v, v}});
    q.setProperties({{{"id", 1}}, {{"id", 2}}});
    static_cast<void (orm::AbstractLazy::*)(const std::vector<std::string> &)>(&orm::AbstractLazy::setProperties);
    static_cast<void (orm::AbstractLazy::*)(std::initializer_list<std::pair<Value, Value>>)>(&orm::AbstractLazy::setProperties);
    static_cast<void (orm::AbstractLazy::*)(std::initializer_list<Row>)>(&orm::AbstractLazy::setProperties);
    static_cast<void (orm::AbstractLazy::*)(const std::list<Row> &)>(&orm::AbstractLazy::setProperties);
    { q[orm::SELECT] } -> std::same_as<std::string &>;
    { q[s] } -> std::same_as<Value &>;
    { q[orm::WHERE] } -> std::same_as<orm::WhereFilter &>;
    { q[orm::Having::HAVING] } -> std::same_as<orm::HavingFilter &>;
    { q[orm::LIMIT] } -> std::same_as<orm::FilteringAbstractLazy &>;
    { q << s << orm::pair{s, v} } -> std::same_as<orm::AbstractLazy &>;
    { view.getFilter() } -> std::same_as<const orm::FilteringAbstractLazy &>;
    { view.properties() } -> std::same_as<Row>;
    { view.queryString() } -> std::same_as<std::string>;
    { view.buildParameterized() } -> std::same_as<orm::ParameterizedQuery>;
});
static_assert(!std::is_convertible_v<const char *, orm::WhereFilter>);
static_assert(!std::is_convertible_v<const char *, orm::HavingFilter>);
static_assert(std::is_convertible_v<orm::MariadbLazy, orm::LazyOrm>);
static_assert(std::is_convertible_v<orm::LazyOrm, orm::PostgreLazy>);
static_assert(std::is_convertible_v<orm::LazyTransaction, orm::TransactionSqlite>);
static_assert(!std::is_same_v<orm::LazyOrm::DBMS_TYPE, orm::LazyTransaction::DBMS_TYPE>);
static_assert(requires(const orm::JoinMariadb &join, const orm::Transaction &tx, const orm::Result &rows) {
    { join.primaryOne() } -> std::same_as<const orm::LazyOrm &>;
    { tx.queries() } -> std::same_as<std::vector<orm::LazyOrm>>;
    { rows.at(0) } -> std::same_as<const orm::ResultRow &>;
    { rows[0]["id"] } -> std::same_as<Value>;
});

TEMPLATE_TEST_CASE("Property overloads distinguish columns, objects and row arrays", "[contract]",
                   orm::MariadbLazy, orm::PostgreLazy, orm::SqliteLazy)
{
    constexpr bool pg = std::same_as<TestType, orm::PostgreLazy>;
    TestType query("items", orm::SELECT);
    query.setProperties({"name", "id"});
    requireQuery(query, pg, "SELECT `id`,`name` FROM items;", "SELECT `id`,`name` FROM items;", {});

    query = TestType("items", orm::INSERT);
    query.setProperties({{"a", "first"}, {"b", ""}, {"c", {}}});
    query.setProperties({{std::string("a"), std::string("last")}});
    query.setProperties({{Value("d"), Value(0)}});
    query.setProperties({{"e", false}});
    REQUIRE(query.batchProperties().empty());
    requireQuery(query, pg, "INSERT INTO items (`a`,`b`,`c`,`d`,`e`) VALUES ('last','',NULL,'0',false) ;",
                 "INSERT INTO items (`a`,`b`,`c`,`d`,`e`) VALUES (?,?,?,?,?) ;",
                 {"last", "", std::monostate{}, 0, false});
    query[orm::BULK_INSERT] = "items";
    query.setProperties({{{"a", "x"}}, {{"a", "y"}}});
    requireQuery(query, pg, "INSERT INTO items (`a`) VALUES ('x'),('y') ;",
                 "INSERT INTO items (`a`) VALUES (?),(?) ;", {"x", "y"});
    query.setProperties({{{"a", "x"}, {"b", "y"}}});
    requireQuery(query, pg, "INSERT INTO items (`a`,`b`) VALUES ('x','y') ;",
                 "INSERT INTO items (`a`,`b`) VALUES (?,?) ;", {"x", "y"});
}

TEMPLATE_TEST_CASE("Condition arrays accept runtime strings and variant tokens", "[contract]",
                   orm::MariadbLazy, orm::PostgreLazy, orm::SqliteLazy)
{
    const std::string field = "state", operation = "=", state = "open";
    const Value count = "[func]COUNT(*)", greater = ">", minimum = 2;
    auto query = QueryBuilderChecks::select<TestType>();
    query[orm::WHERE] = {{field, operation, state}, {"OR"}, {Value("id"), Value(5)}};
    query[orm::GROUPBY] = "id";
    query[orm::Having::HAVING] = {{count, greater, minimum}};
    requireQuery(query, std::same_as<TestType, orm::PostgreLazy>,
        "SELECT `id` FROM items WHERE ((`state` = 'open') OR (`id` = '5')) GROUP BY `id` HAVING (COUNT(*) > '2') ;",
        "SELECT `id` FROM items WHERE ((`state` = ?) OR (`id` = ?)) GROUP BY `id` HAVING (COUNT(*) > ?) ;",
        {"open", 5, 2});
    REQUIRE(orm::WhereFilter("id > 0").toString() == " WHERE id > 0 ");
    REQUIRE(orm::HavingFilter("COUNT(*) > 1").toString() == " HAVING COUNT(*) > 1 ");
}

TEST_CASE("Raw parameter keys and shorthand are independent of COUNT projection syntax", "[contract]")
{
    for (auto db : {orm::LazyOrm::MariaDB, orm::LazyOrm::Postgres, orm::LazyOrm::Sqlite3}) {
        orm::LazyOrm query;
        const std::string sql = db == orm::LazyOrm::Postgres ? "SELECT $1,$2,$3;" : "SELECT ?,?,?;";
        query[orm::RAW_QUERY] = sql;
        query << "COUNT(*)";
        query.setProperty("count (a)", 42);
        query.setProperties({{"count(b)", ""}});
        REQUIRE(query[orm::COUNT_PROPS].empty());
        REQUIRE(query.queryString(db) == "SELECT 'COUNT(*)','42','';");
        const auto bound = query.buildParameterized(db);
        REQUIRE(bound.sql == sql);
        REQUIRE(bound.params == std::vector<Value>{"COUNT(*)", 42, ""});
        query << orm::pair{"COUNT(*)", "replacement"};
        REQUIRE(query.queryString(db) == "SELECT 'replacement','42','';");
        REQUIRE(query.buildParameterized(db).params == std::vector<Value>{"replacement", 42, ""});
    }
}

TEST_CASE("Named filter directions and one-element limits agree with subscripts", "[contract]")
{
    for (auto db : {orm::LazyOrm::MariaDB, orm::LazyOrm::Postgres, orm::LazyOrm::Sqlite3}) {
        const bool pg = db == orm::LazyOrm::Postgres;
        orm::LazyOrm query;
        query[orm::SELECT] = "items";
        query << "id";
        auto &filters = query[orm::LIMIT];
        filters.setFilter({"ORDERBY_DESC", "id"});
        filters.setFilter({"limit", "3,7"});
        const auto expected = QueryBuilderChecks::dialectSql(
            pg ? "SELECT `id` FROM items ORDER BY `id` DESC LIMIT 3 OFFSET 7 ;"
               : "SELECT `id` FROM items ORDER BY `id` DESC LIMIT 3,7 ;", pg);
        REQUIRE(query.queryString(db) == expected);
        const auto bound = query.buildParameterized(db);
        REQUIRE(bound.sql == QueryBuilderChecks::dialectSql(
            "SELECT `id` FROM items ORDER BY `id` DESC LIMIT ? OFFSET ? ;", pg, true));
        const std::vector<Value> values = pg ? std::vector<Value>{3LL, 7LL} : std::vector<Value>{7LL, 3LL};
        REQUIRE(bound.params == values);
        query[orm::LIMIT] = {{"3,7"}};
        REQUIRE(query.queryString(db) == expected);
        REQUIRE(query.buildParameterized(db).params == values);
        filters.setFilter({"OrderBy_Asc", "id"});
        REQUIRE(query.queryString(db).find(" ASC LIMIT") != std::string::npos);
        REQUIRE(query.buildParameterized(db).sql.find(" ASC LIMIT") != std::string::npos);
        query[orm::LIMIT] = {{"3,"}};
        REQUIRE(query.queryString(db).empty());
        REQUIRE(query.buildParameterized(db).sql.empty());
        REQUIRE(query.buildParameterized(db).params.empty());
    }
}

TEMPLATE_TEST_CASE("Bulk updates reject unsupported clauses without losing reusable batch state", "[contract]",
                   orm::MariadbLazy, orm::PostgreLazy, orm::SqliteLazy)
{
    TestType query("items", orm::BULK_UPDATE);
    query[orm::PrimaryKey] = "id";
    query.setProperties({{{"id", 1}, {"name", "one"}}, {{"id", 2}, {"name", "two"}}});
    query[orm::WHERE] = {{"active", true}};
    const auto sql = query.queryString();
    const auto bound = query.buildParameterized();
    REQUIRE_FALSE(sql.empty());
    REQUIRE(bound.params.size() == 5);
    for (auto clause : {orm::LIMIT, orm::GROUPBY, orm::ORDERBY_DESC}) {
        query[clause] = clause == orm::LIMIT ? Value(1) : Value("id");
        REQUIRE(query.queryString().empty());
        REQUIRE(query.buildParameterized().sql.empty());
        REQUIRE(query.buildParameterized().params.empty());
        const orm::LazyTransaction tx({query});
        for (auto db : {orm::LazyTransaction::MariaDB, orm::LazyTransaction::Postgres, orm::LazyTransaction::Sqlite3}) {
            REQUIRE(tx.queryString(db).empty());
            REQUIRE(tx.queryStringWithoutBegining(db).empty());
        }
        query[clause] = orm::FilterVariant{};
        REQUIRE(query.queryString() == sql);
        REQUIRE(query.buildParameterized().sql == bound.sql);
        REQUIRE(query.buildParameterized().params == bound.params);
    }
}

TEST_CASE("C string overloads reject missing names and condition text", "[contract]")
{
    const char *missing = nullptr;
    orm::LazyOrm query;
    REQUIRE_THROWS_AS(query.setProperties({missing, "b"}), std::invalid_argument);
    REQUIRE_THROWS_AS(query.setProperties({{missing, "value"}}), std::invalid_argument);
    REQUIRE(query.properties().empty());
    REQUIRE_THROWS_AS(orm::WhereFilter(missing), std::invalid_argument);
    REQUIRE_THROWS_AS(orm::HavingFilter(missing), std::invalid_argument);
}
