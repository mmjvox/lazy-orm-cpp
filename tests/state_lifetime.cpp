#include "LazyOrm.h"
#include "LazyTransaction.h"
#include "TransactionMariadb.h"
#include "TransactionPostgre.h"
#include "TransactionSqlite.h"
#include "JoinMariadb.h"
#include "DbList.h"
#include "RawQueryHelper.h"
#include <catch2/catch_all.hpp>
#include <memory>
#include <type_traits>
#include <utility>
#include <cmath>
#include <limits>

namespace orm = LazyOrm;

TEST_CASE("DbVariant preserves integer digits and scientific exponents", "[phase5][conversion]")
{
    const auto maximum = std::numeric_limits<unsigned long long>::max();
    REQUIRE(orm::DbVariant(maximum).toString() == std::to_string(maximum));
    REQUIRE(orm::DbVariant(maximum).toLongLong() == 0);
    REQUIRE(orm::DbVariant(std::to_string(maximum)).toULongLong() == maximum);
    REQUIRE(orm::DbVariant(std::to_string(maximum) + "0").toULongLong() == 0);
    REQUIRE(orm::DbVariant("-1").toULongLong() == 0);
    REQUIRE(orm::DbVariant(10000001LL).setQuote() == "'10000001'");
    REQUIRE(orm::DbVariant(1e10L).toString() == "1.000000e+10");
    REQUIRE(orm::DbVariant(1e-10L).toString() == "1.000000e-10");
    REQUIRE(orm::DbVariant(std::numeric_limits<long double>::max()).toString().find('e') != std::string::npos);
    orm::DbVariant text = "NULL";
    REQUIRE_FALSE(text.isMonostate());
    REQUIRE(text == "NULL");
    REQUIRE_FALSE(text == "other");
    REQUIRE(text.startsWith("Nu", false));
    REQUIRE_FALSE(text.startsWith("Nu"));
    REQUIRE_FALSE(orm::DbVariant(-1).toBool());
    REQUIRE(orm::DbVariant("false").toBool());
}

TEST_CASE("Empty lists typed NULL and sentinel shaped blobs retain distinct types", "[phase5][conversion]")
{
    orm::DbList empty;
    REQUIRE(empty.isList());
    REQUIRE(empty.toList().empty());
    REQUIRE_FALSE(empty.toBool());
    const auto blob = orm::DbVariant("NULL").toBlob();
    orm::DbVariant values = orm::DbList{1, std::monostate{}, "NULL", blob};
    auto saved = values.toList();
    REQUIRE(values.toString() == "[no'](1,NULL,NULL,'NULL')");
    values.set(42);
    REQUIRE(saved.at(1).typeName().empty());
    REQUIRE(saved.at(2).typeName() == "string");
    REQUIRE(saved.at(3).isBlob());
    REQUIRE(saved.at(3).toBlob() == blob);
    REQUIRE_THROWS_AS(saved.at(4), std::out_of_range);
    REQUIRE(orm::DbList({1, std::monostate{}, 3}).toString() == "[no'](1,NULL,3)");
    orm::LazyOrm query;
    query[orm::RAW_QUERY] = "SELECT ?, ?, ?;";
    query["a"] = std::monostate{};
    query["b"] = "NULL";
    query["c"] = blob;
    REQUIRE(query.queryString(orm::LazyOrm::MariaDB) == "SELECT NULL, NULL, 'NULL';");
    const auto bound = query.buildParameterized(orm::LazyOrm::MariaDB);
    REQUIRE(bound.params.size() == 3);
    REQUIRE(bound.params[0].typeName().empty());
    REQUIRE(bound.params[1].typeName() == "string");
    REQUIRE(bound.params[2].isBlob());
    query = orm::LazyOrm{};
    query[orm::SELECT] = "t";
    query << "id";
    query[orm::WHERE] = {{"data", blob}};
    for (auto dialect : {orm::LazyOrm::MariaDB, orm::LazyOrm::Postgres, orm::LazyOrm::Sqlite3}) {
        REQUIRE(query.queryString(dialect).find(" = 'NULL'") != std::string::npos);
        REQUIRE(query.buildParameterized(dialect).params.at(0).toBlob() == blob);
    }
}

TEST_CASE("Raw contracts and generic dispatch reject unsupported input", "[phase5][raw]")
{
    namespace raw = LazyOrm::RawQuery;
    orm::MariadbLazy unsupported("items", static_cast<orm::Query>(999));
    REQUIRE(unsupported.queryString().empty());
    REQUIRE(unsupported.buildParameterized().sql.empty());
    unsupported[static_cast<orm::Filters>(999)] = 8;
    REQUIRE(unsupported.getFilter().reservedFilter() == orm::None);
    REQUIRE(unsupported.getFilter().limitConditions().empty());
    REQUIRE(orm::LazyTransaction{}.queryString(static_cast<orm::LazyTransaction::DBMS_TYPE>(999)).empty());
    REQUIRE_FALSE(raw::scan("SELECT 1", static_cast<raw::Dialect>(99)).valid);
    const auto scan = raw::scan("SELECT $1", raw::Dialect::PostgreSQL);
    REQUIRE_FALSE(raw::numberedContractSatisfied(scan, std::numeric_limits<size_t>::max()));
    orm::LazyOrm query;
    const orm::AbstractLazy &base = query;
    REQUIRE(query.queryString(static_cast<orm::LazyOrm::DBMS_TYPE>(999)).empty());
    for (auto type : {orm::RAW_QUERY, orm::CONTAINS, orm::COUNT}) {
        query[type] = type == orm::RAW_QUERY ? "SELECT 1" : "items";
        REQUIRE(base.queryString().empty());
        REQUIRE(base.query_with_trim_consecutive_spaces().empty());
        REQUIRE_FALSE(query.queryString(orm::LazyOrm::Postgres).empty());
    }
    query[orm::RAW_QUERY] = "SELECT ?2";
    query["x"] = 7;
    REQUIRE(query.queryString(orm::LazyOrm::Sqlite3).empty());
    REQUIRE(query.buildParameterized(orm::LazyOrm::Sqlite3).sql.empty());
    query.setTabeName("SELECT ?");
    REQUIRE(query.queryString(orm::LazyOrm::Sqlite3) == "SELECT '7'");
}

TEST_CASE("JOIN helpers reject missing tables and partial projections", "[phase5][join]")
{
    orm::JoinMariadb join;
    orm::LazyOrm child;
    child << "id";
    REQUIRE(join.propertiesToJoinedString(child).empty());
    child[orm::SELECT] = "b";
    orm::Joined joined(orm::LeftJoin, child, "a_id", "id");
    REQUIRE(join.joinedToString(joined).empty());
    join[orm::Primary][orm::SELECT] = "a";
    REQUIRE(join.joinedToString(joined) == "LEFT JOIN `b` ON `a`.`id` = `b`.`a_id`");
    for (const auto key : {"", " ", "[func]", "[no']"}) {
        auto bad = child;
        bad << key;
        join[orm::Joins] = {{orm::LeftJoin, bad, "a_id", "id"}};
        REQUIRE(join.propertiesToJoinedString(bad).empty());
        REQUIRE(join.queryString().empty());
    }
}

template<class Query>
void requireFailure(const Query &query)
{
    REQUIRE(query.queryString().empty());
    const auto bound = query.buildParameterized();
    REQUIRE(bound.sql.empty());
    REQUIRE(bound.params.empty());
}

TEMPLATE_TEST_CASE("unterminated RAW_QUERY tokens fail without retaining SQL or parameters",
                   "[phase5][error][raw][state]", orm::MariadbLazy, orm::PostgreLazy, orm::SqliteLazy)
{
    TestType query;
    query[orm::RAW_QUERY] = "SELECT 1;";
    const auto good = query.buildParameterized();
    REQUIRE_FALSE(good.sql.empty());
    std::vector<std::string> malformed{
        "SELECT 'unfinished", "SELECT \"unfinished", "SELECT `unfinished",
        "SELECT 'escaped''", "SELECT \"escaped\"\"", "SELECT `escaped``"};
    if constexpr (std::is_same_v<TestType, orm::PostgreLazy>) {
        malformed.push_back("SELECT $body$unfinished");
        malformed.push_back("SELECT 1 /* outer /* inner */");
        malformed.push_back("SELECT E'unfinished\\'");
    }
    if constexpr (!std::is_same_v<TestType, orm::SqliteLazy>) {
        malformed.push_back("SELECT 1 /* unfinished");
    } else {
        malformed.push_back("SELECT [unfinished");
    }
    for (const auto &sql : malformed) {
        CAPTURE(sql);
        query.setTabeName(sql);
        requireFailure(query);
        REQUIRE(query.tabeName() == sql);
        REQUIRE(query.properties().empty());
        query.setTabeName("SELECT 1;");
        REQUIRE(query.queryString() == good.sql);
        REQUIRE(query.buildParameterized().sql == good.sql);
    }
    query.setTabeName(" \t\r\n");
    requireFailure(query);
}

TEMPLATE_TEST_CASE("RAW_QUERY failures and parameter collection are reusable snapshots",
                   "[phase5][error][raw][state]", orm::MariadbLazy, orm::PostgreLazy, orm::SqliteLazy)
{
    TestType query;
    const std::string sql = std::is_same_v<TestType, orm::PostgreLazy> ? "SELECT $1;" : "SELECT ?;";
    query[orm::RAW_QUERY] = sql;
    requireFailure(query);
    query["value"] = 7;
    const auto saved = query.buildParameterized();
    REQUIRE(saved.sql == sql);
    REQUIRE(saved.params.size() == 1);
    for (int i = 0; i < 3; ++i) {
        REQUIRE(query.buildParameterized().params.size() == 1);
        REQUIRE(query.queryString() == "SELECT '7';");
    }
    query["value"] = 9;
    REQUIRE(saved.params[0].toLongLong() == 7);
    REQUIRE(query.buildParameterized().params[0].toLongLong() == 9);
    query.setTabeName(sql + " SELECT 'unfinished");
    requireFailure(query);
    REQUIRE(query.properties().size() == 1);
    query.setTabeName(sql);
    REQUIRE(query.buildParameterized().params[0].toLongLong() == 9);
    query["extra"] = 10;
    requireFailure(query);
    REQUIRE(query.properties().size() == 2);
    query = TestType{};
    requireFailure(query);
    query[orm::RAW_QUERY] = sql;
    query << "shorthand";
    REQUIRE(query.queryString() == "SELECT 'shorthand';");
    auto copy = query;
    copy["shorthand"] = "explicit";
    REQUIRE(copy.queryString() == "SELECT 'explicit';");
    REQUIRE(query.queryString() == "SELECT 'shorthand';");
    REQUIRE(saved.sql == sql);
}

TEMPLATE_TEST_CASE("bulk failure replaces prior output and supports subsequent replacement",
                   "[phase5][error][bulk][state]", orm::MariadbLazy, orm::PostgreLazy, orm::SqliteLazy)
{
    for (const auto type : {orm::BULK_INSERT, orm::BULK_UPDATE}) {
        TestType query;
        query[type] = "items";
        query.setPrimaryKey("id");
        const std::list<std::map<orm::DbVariant, orm::DbVariant>> rows{
            {{"id", 1}, {"value", "one"}}, {{"id", 2}, {"value", "two"}}};
        query.setProperties(rows);
        const auto goodSql = query.queryString();
        const auto good = query.buildParameterized();
        REQUIRE_FALSE(goodSql.empty());
        REQUIRE(good.params.size() == 4);
        query.setProperties(std::list<std::map<orm::DbVariant, orm::DbVariant>>{
            rows.front(), {{"id", 2}, {"wrong", "bad"}}});
        requireFailure(query);
        REQUIRE(query.batchProperties().size() == 2);
        query.setProperties(rows);
        REQUIRE(query.queryString() == goodSql);
        REQUIRE(query.buildParameterized().sql == good.sql);
        REQUIRE(query.buildParameterized().params.size() == 4);
        query.setProperties(std::list<std::map<orm::DbVariant, orm::DbVariant>>{});
        requireFailure(query);
    }
}

TEMPLATE_TEST_CASE("transaction SQL rejects any child generation failure as a whole",
                   "[phase5][error][transaction][state]",
                   orm::TransactionMariadb, orm::TransactionPostgre, orm::TransactionSqlite)
{
    orm::LazyOrm valid, invalid;
    valid[orm::RAW_QUERY] = "SELECT 1;";
    for (const int position : {0, 1, 2}) {
        TestType transaction;
        for (int i = 0; i < 3; ++i) transaction.append(i == position ? invalid : valid);
        REQUIRE(transaction.queryString().empty());
        REQUIRE(transaction.queryStringWithoutBegining().empty());
        REQUIRE(transaction.query_with_trim_consecutive_spaces().empty());
        REQUIRE(transaction.queries().size() == 3);
        REQUIRE(transaction.queries()[position].queryType() == orm::UNDEFINED);
        TestType replacement({valid});
        transaction = replacement;
        REQUIRE_FALSE(transaction.queryString().empty());
        REQUIRE(transaction.queryStringWithoutBegining() == "SELECT 1; ");
        REQUIRE(transaction.queryString() == replacement.queryString());
    }
}

TEST_CASE("generic dispatch failures do not alter reusable state", "[phase5][error][state]")
{
    orm::LazyOrm query;
    query[orm::SELECT] = "items";
    query << "id";
    query[orm::WHERE] = {{"id", 7}};
    const auto invalid = static_cast<orm::LazyOrm::DBMS_TYPE>(3);
    REQUIRE(query.queryString(invalid).empty());
    REQUIRE(query.buildParameterized(invalid).sql.empty());
    REQUIRE(query.buildParameterized(invalid).params.empty());
    for (const auto dbms : {orm::LazyOrm::MariaDB, orm::LazyOrm::Postgres, orm::LazyOrm::Sqlite3}) {
        REQUIRE_FALSE(query.queryString(dbms).empty());
        REQUIRE(query.buildParameterized(dbms).params.size() == 1);
        auto copy = query;
        copy[orm::WHERE].setWhereFilterVector({});
        REQUIRE(copy.buildParameterized(dbms).params.empty());
        REQUIRE(query.buildParameterized(dbms).params.size() == 1);
        copy.setQueryType(static_cast<orm::Query>(31));
        REQUIRE(copy.queryString(dbms).empty());
        REQUIRE(copy.buildParameterized(dbms).sql.empty());
        REQUIRE(copy.buildParameterized(dbms).params.empty());
    }
    orm::LazyTransaction transaction({query});
    REQUIRE(transaction.queryString(static_cast<orm::LazyTransaction::DBMS_TYPE>(3)).empty());
    for (const auto dbms : {orm::LazyTransaction::MariaDB, orm::LazyTransaction::Postgres, orm::LazyTransaction::Sqlite3}) {
        REQUIRE_FALSE(transaction.queryString(dbms).empty());
        transaction.append(orm::LazyOrm{});
        REQUIRE(transaction.queryString(dbms).empty());
        REQUIRE(transaction.queryStringWithoutBegining(dbms).empty());
        transaction = orm::LazyTransaction({query});
    }
}

template<class Concrete>
struct DestructionProbe : Concrete {
    bool &destroyed;
    explicit DestructionProbe(bool &flag) : destroyed(flag) {}
    ~DestructionProbe() { destroyed = true; }
};

TEMPLATE_TEST_CASE("public polymorphic bases destroy derived resources",
                   "[phase5][lifetime]", orm::AbstractLazy, orm::FilteringAbstractLazy,
                   orm::WhereFilter, orm::Transaction, orm::JoinAbstract)
{
    REQUIRE(std::has_virtual_destructor_v<TestType>);
    bool destroyed = false;
    using Concrete = std::conditional_t<std::is_same_v<TestType, orm::AbstractLazy>, orm::MariadbLazy,
        std::conditional_t<std::is_same_v<TestType, orm::FilteringAbstractLazy>, orm::MariadbFilteringLazy,
        std::conditional_t<std::is_same_v<TestType, orm::Transaction>, orm::TransactionMariadb,
        std::conditional_t<std::is_same_v<TestType, orm::JoinAbstract>, orm::JoinMariadb, orm::WhereFilter>>>>;
    {
        std::unique_ptr<TestType> owner = std::make_unique<DestructionProbe<Concrete>>(destroyed);
    }
    REQUIRE(destroyed);
}

TEST_CASE("failed variant conversions preserve the stored value and allow reuse", "[phase5][conversion][state]")
{
    for (const std::string invalid : {"", " ", "not-a-number", "12oops", "1e99999"}) {
        CAPTURE(invalid);
        orm::DbVariant value = invalid;
        REQUIRE(value.toLongLong() == 0);
        REQUIRE(value.toULongLong() == 0);
        REQUIRE(value.toLongDouble() == 0);
        REQUIRE(value.toString() == invalid);
        value.alterStringToBestMatchType();
        REQUIRE(value.typeName() == "string");
        REQUIRE(value.toString() == invalid);
        value.alterStringToNumber();
        REQUIRE(value.typeName() == "string");
        REQUIRE(value.toString() == invalid);
        value = "42";
        value.alterStringToNumber();
        REQUIRE(value.typeName() == "float");
        REQUIRE(value.toLongLong() == 42);
    }
}

TEST_CASE("moving generic filter state does not move its shared virtual base repeatedly", "[phase5][filter][lifetime]")
{
    orm::FilteringLazy source;
    source.setFilter(orm::ORDERBY_DESC, "id");
    source.setFilter(orm::GROUPBY, "kind");
    source.setFilter(orm::LIMIT, 7);
    orm::FilteringLazy destination;
    destination = std::move(source);
    REQUIRE(destination.orderConditions().toDbVariants().size() == 1);
    REQUIRE(destination.orderConditions().toDbVariants()[0].toString() == "id");
    REQUIRE(destination.groupConditions().toDbVariants().size() == 1);
    REQUIRE(destination.limitConditions().toDbVariants().size() == 1);
    REQUIRE(orm::MariadbFilteringLazy(destination).orderByString() == " ORDER BY `id` DESC ");
    source.setFilter(orm::ORDERBY, "reused");
    REQUIRE(source.orderConditions().toDbVariants()[0].toString() == "reused");
    REQUIRE(destination.orderConditions().toDbVariants()[0].toString() == "id");
}

TEST_CASE("numeric conversion rejects nonfinite and exclusive integer upper bounds", "[phase5][conversion][error]")
{
    const auto signedBound = std::ldexp(1.0L, std::numeric_limits<long long>::digits);
    const auto unsignedBound = std::ldexp(1.0L, std::numeric_limits<unsigned long long>::digits);
    for (const auto value : {signedBound, std::numeric_limits<long double>::infinity(),
                             std::numeric_limits<long double>::quiet_NaN()}) {
        orm::DbVariant variant = value;
        REQUIRE(variant.toLongLong() == 0);
        REQUIRE(variant.typeName() == "float");
    }
    for (const auto value : {unsignedBound, -1.0L, std::numeric_limits<long double>::infinity(),
                             std::numeric_limits<long double>::quiet_NaN()}) {
        orm::DbVariant variant = value;
        REQUIRE(variant.toULongLong() == 0);
        REQUIRE(variant.typeName() == "float");
    }
    REQUIRE(orm::DbVariant(-signedBound).toLongLong() == std::numeric_limits<long long>::min());
    REQUIRE(orm::DbVariant(42.75L).toLongLong() == 42);
    REQUIRE(orm::DbVariant(42.75L).toULongLong() == 42);
}

TEST_CASE("character classification accepts high-byte string data", "[phase5][conversion][state]")
{
    const std::string name = "\xFF" "A";
    orm::DbVariant value = name;
    REQUIRE(value.toLowerString() == "\xFF" "a");
    REQUIRE(value.toUpperString() == name);
    REQUIRE(value.toString() == name);
    orm::MariadbLazy query("items", orm::SELECT);
    query << name;
    REQUIRE(query.properties().size() == 1);
    REQUIRE(query.properties().begin()->first.toString() == name);
}

TEST_CASE("unsigned comparisons use the public conversion contract", "[phase5][conversion][error]")
{
    for (auto value : {orm::DbVariant(42), orm::DbVariant("42"), orm::DbVariant(42.0L), orm::DbVariant(42ULL)}) {
        REQUIRE(value == 42ULL);
        REQUIRE(value.toULongLong() == 42);
    }
    orm::DbVariant invalid = "invalid";
    REQUIRE(invalid == 0ULL); // Numeric getters retain their zero-on-failure convention.
    REQUIRE(invalid.typeName() == "string");
    REQUIRE(invalid.toString() == "invalid");
    invalid = true;
    REQUIRE(invalid == 1ULL);
}

TEMPLATE_TEST_CASE("query move and replacement retain independent complete snapshots", "[phase5][lifetime][state]",
                   orm::MariadbLazy, orm::PostgreLazy, orm::SqliteLazy)
{
    TestType original;
    original[orm::SELECT] = "items";
    original << "id";
    original[orm::WHERE] = {{"id", 7}};
    original[orm::LIMIT] = 3;
    const auto expected = original.queryString();
    auto bound = original.buildParameterized();
    TestType moved(std::move(original));
    REQUIRE(moved.queryString() == expected);
    original = TestType{};
    requireFailure(original);
    original[orm::RAW_QUERY] = "SELECT 1;";
    REQUIRE(original.queryString() == "SELECT 1;");
    TestType assigned;
    assigned = std::move(moved);
    REQUIRE(assigned.queryString() == expected);
    moved = TestType{};
    REQUIRE(assigned.queryString() == expected);
    REQUIRE(bound.params.size() == 2);
    bound = orm::ParameterizedQuery{};
    REQUIRE(bound.sql.empty());
    REQUIRE(bound.params.empty());
}

TEMPLATE_TEST_CASE("a logical-only WHERE or HAVING cannot silently remove a restriction",
                   "[phase5][error][state]", orm::MariadbLazy, orm::PostgreLazy, orm::SqliteLazy)
{
    for (const auto type : {orm::SELECT, orm::UPDATE, orm::DELETE, orm::COUNT, orm::CONTAINS, orm::BULK_UPDATE}) {
        TestType query;
        query[type] = "items";
        query["id"] = 7;
        query.setPrimaryKey("id");
        query.setProperties(std::list<std::map<orm::DbVariant, orm::DbVariant>>{{{"id", 1}, {"value", 2}}});
        query[orm::WHERE] = orm::WhereFilter(std::string("AND"));
        REQUIRE_FALSE(query.whereFilter().empty());
        requireFailure(query);
        query[orm::WHERE].setWhereFilterVector({});
        REQUIRE_FALSE(query.queryString().empty());
        REQUIRE_FALSE(query.buildParameterized().sql.empty());
    }
    TestType query;
    query[orm::SELECT] = "items";
    query << "id";
    query[orm::Having::HAVING] = orm::HavingFilter(std::string("NOT"));
    requireFailure(query);
    query[orm::Having::HAVING].setWhereFilterVector({});
    REQUIRE_FALSE(query.queryString().empty());
}

class JoinWithConditions : public orm::JoinMariadb {
public:
    void condition(const orm::WhereFilter &filter) { mWhereFilter = filter; }
    void having(const orm::HavingFilter &filter) { mHavingFilter = filter; }
};

TEST_CASE("join copy assignment replaces nested filter state", "[phase5][join][state]")
{
    JoinWithConditions source, destination;
    source[orm::Primary][orm::SELECT] = "items";
    source[orm::Primary] << "id";
    destination = source;
    destination.condition(orm::WhereFilter{{"stale", 9}});
    destination.having(orm::HavingFilter{{"stale", 8}});
    source.condition(orm::WhereFilter{{"id", 7}});
    source.having(orm::HavingFilter{{"id", 6}});
    const auto expected = source.queryString();
    destination = source;
    REQUIRE(destination.queryString() == expected);
    destination = destination;
    REQUIRE(destination.queryString() == expected);
    JoinWithConditions empty;
    empty[orm::Primary] = source[orm::Primary];
    destination = empty;
    REQUIRE(destination.queryString() == empty.queryString());
    REQUIRE(source.queryString() == expected);
    empty.condition(orm::WhereFilter(std::string("AND")));
    REQUIRE(empty.queryString().empty());
}
