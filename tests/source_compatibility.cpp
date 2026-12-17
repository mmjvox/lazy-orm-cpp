#include "query_builder_checks.h"
#include "DbList.h"
#include "FilteringLazy.h"
#include "FilterVariant.h"
#include "HavingFilter.h"
#include "JoinAbstract.h"
#include "JoinMariadb.h"
#include "LazyOrm.h"
#include "LazyTransaction.h"
#include "MariadbFilteringLazy.h"
#include "MariadbLazy.h"
#include "ParameterizedQuery.h"
#include "PostgreFilteringLazy.h"
#include "PostgreLazy.h"
#include "RawQueryHelper.h"
#include "Result.h"
#include "ResultRow.h"
#include "SqliteFilteringLazy.h"
#include "SqliteLazy.h"
#include "Transaction.h"
#include "TransactionMariadb.h"
#include "TransactionPostgre.h"
#include "TransactionSqlite.h"
#include "WhereFilter.h"
#include "WhereFilterPostgre.h"

#include <catch2/catch_all.hpp>
#include <concepts>
#include <list>
#include <map>
#include <memory>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

namespace orm = LazyOrm;
using QueryBuilderChecks::requireQuery;
using Value = orm::DbVariant;
using Row = std::map<Value, Value>;
using Batch = std::list<Row>;

// 1. Implicit and explicit conversions across query, filter, condition, transaction, and variant types.
static_assert(std::is_convertible_v<orm::MariadbLazy, orm::LazyOrm>);
static_assert(std::is_convertible_v<orm::PostgreLazy, orm::LazyOrm>);
static_assert(std::is_convertible_v<orm::SqliteLazy, orm::LazyOrm>);
static_assert(std::is_convertible_v<orm::LazyOrm, orm::MariadbLazy>);
static_assert(std::is_convertible_v<orm::LazyOrm, orm::PostgreLazy>);
static_assert(std::is_convertible_v<orm::LazyOrm, orm::SqliteLazy>);
static_assert(std::is_convertible_v<orm::MariadbLazy, orm::PostgreLazy>);
static_assert(std::is_convertible_v<orm::MariadbFilteringLazy, orm::FilteringLazy>);
static_assert(std::is_convertible_v<orm::FilteringLazy, orm::SqliteFilteringLazy>);
static_assert(std::is_convertible_v<orm::TransactionMariadb, orm::TransactionSqlite>);
static_assert(std::is_convertible_v<orm::TransactionPostgre, orm::TransactionMariadb>);
static_assert(std::is_convertible_v<orm::WhereFilter, orm::WhereFilterPostgre>);
static_assert(std::is_convertible_v<orm::HavingFilter, orm::WhereFilter>);
static_assert(std::is_convertible_v<std::string, orm::WhereFilter>);
static_assert(std::is_convertible_v<Value, orm::WhereFilter>);
static_assert(std::is_constructible_v<orm::WhereFilter, const char *>);
static_assert(std::is_constructible_v<orm::WhereFilter, char *>);
static_assert(!std::is_convertible_v<const char *, orm::WhereFilter>);
static_assert(!std::is_convertible_v<char *, orm::WhereFilter>);
static_assert(std::is_constructible_v<orm::HavingFilter, const char *>);
static_assert(std::is_constructible_v<orm::HavingFilter, char *>);
static_assert(!std::is_convertible_v<const char *, orm::HavingFilter>);
static_assert(!std::is_convertible_v<char *, orm::HavingFilter>);
static_assert(std::is_convertible_v<orm::DbList, Value>);
static_assert(std::is_convertible_v<Value, orm::FilterVariant>);
static_assert(std::is_convertible_v<std::vector<Value>, orm::FilterVariant>);

// 2. Assignment, copy, move, and hidden-overload contracts.
static_assert(std::is_same_v<decltype(std::declval<orm::AbstractLazy &>() = std::declval<const orm::AbstractLazy &>()), orm::AbstractLazy &>);
static_assert(std::is_same_v<decltype(std::declval<orm::MariadbLazy &>() = std::declval<const orm::AbstractLazy &>()), void>);
static_assert(std::is_same_v<decltype(std::declval<orm::MariadbLazy &>() = std::declval<const orm::MariadbLazy &>()), void>);
static_assert(std::is_same_v<decltype(std::declval<orm::LazyOrm &>() = std::declval<const orm::LazyOrm &>()), void>);
static_assert(std::is_same_v<decltype(std::declval<orm::FilteringAbstractLazy &>() = std::declval<const orm::FilteringAbstractLazy &>()), orm::FilteringAbstractLazy &>);
static_assert(std::is_same_v<decltype(std::declval<orm::MariadbFilteringLazy &>() = std::declval<const orm::FilteringAbstractLazy &>()), void>);
static_assert(!std::is_assignable_v<orm::MariadbFilteringLazy &, const orm::FilterVariant &>);
static_assert(std::is_same_v<decltype(std::declval<orm::WhereFilter &>() = std::declval<const orm::WhereFilter &>()), void>);
static_assert(std::is_same_v<decltype(std::declval<orm::HavingFilter &>() = std::declval<const orm::HavingFilter &>()), orm::HavingFilter &>);
static_assert(!std::is_assignable_v<orm::HavingFilter &, const orm::WhereFilter &>);
static_assert(std::is_assignable_v<orm::WhereFilter &, const orm::HavingFilter &>);
static_assert(std::is_assignable_v<orm::WhereFilterPostgre &, const orm::WhereFilter &>);
static_assert(std::is_same_v<decltype(std::declval<orm::Transaction &>() = std::declval<const orm::Transaction &>()), orm::Transaction &>);
static_assert(std::is_same_v<decltype(std::declval<orm::TransactionSqlite &>() = std::declval<const orm::Transaction &>()), void>);
static_assert(!std::is_assignable_v<orm::LazyTransaction &, const orm::Transaction &>);
static_assert(std::is_nothrow_move_constructible_v<orm::ResultRow>);
static_assert(std::is_nothrow_move_assignable_v<orm::ResultRow>);
static_assert(!std::is_nothrow_move_constructible_v<orm::Result>);
static_assert(std::is_same_v<decltype(std::declval<const orm::ResultRow &>().at(0ULL)), Value>);
static_assert(std::is_same_v<decltype(std::declval<orm::ResultRow &>().at(0)), Value>);

// 3. Member-pointer expressions for overloaded public methods.
static_assert(requires {
    static_cast<void (orm::AbstractLazy::*)(const std::vector<std::string> &)>(&orm::AbstractLazy::setProperties);
    static_cast<void (orm::AbstractLazy::*)(std::initializer_list<std::pair<Value, Value>>)>(&orm::AbstractLazy::setProperties);
    static_cast<void (orm::AbstractLazy::*)(std::initializer_list<Row>)>(&orm::AbstractLazy::setProperties);
    static_cast<void (orm::AbstractLazy::*)(const Batch &)>(&orm::AbstractLazy::setProperties);

    static_cast<std::string & (orm::AbstractLazy::*)(const orm::Query &)>(&orm::AbstractLazy::operator[]);
    static_cast<Value & (orm::AbstractLazy::*)(const std::string &)>(&orm::AbstractLazy::operator[]);
    static_cast<orm::FilteringAbstractLazy & (orm::AbstractLazy::*)(const orm::Filters &)>(&orm::AbstractLazy::operator[]);
    static_cast<orm::WhereFilter & (orm::AbstractLazy::*)(const orm::NestedWhere &)>(&orm::AbstractLazy::operator[]);
    static_cast<orm::HavingFilter & (orm::AbstractLazy::*)(const orm::Having &)>(&orm::AbstractLazy::operator[]);
    static_cast<std::string & (orm::AbstractLazy::*)(const orm::Primary_Key &)>(&orm::AbstractLazy::operator[]);
    static_cast<std::vector<std::string> & (orm::AbstractLazy::*)(const orm::Unique_Keys &)>(&orm::AbstractLazy::operator[]);
    static_cast<std::list<Value> & (orm::AbstractLazy::*)(const orm::Count &)>(&orm::AbstractLazy::operator[]);

    static_cast<orm::AbstractLazy & (orm::AbstractLazy::*)(const std::string &)>(&orm::AbstractLazy::operator<<);
    static_cast<orm::AbstractLazy & (orm::AbstractLazy::*)(const std::pair<Value, Value> &)>(&orm::AbstractLazy::operator<<);

    static_cast<std::string (orm::AbstractLazy::*)() const>(&orm::AbstractLazy::queryString);
    static_cast<orm::ParameterizedQuery (orm::AbstractLazy::*)() const>(&orm::AbstractLazy::buildParameterized);
    static_cast<std::string (orm::LazyOrm::*)(const orm::LazyOrm::DBMS_TYPE &) const>(&orm::LazyOrm::queryString);
    static_cast<orm::ParameterizedQuery (orm::LazyOrm::*)(const orm::LazyOrm::DBMS_TYPE &) const>(&orm::LazyOrm::buildParameterized);

    static_cast<void (orm::FilteringAbstractLazy::*)(std::initializer_list<orm::FilterVariant>)>(&orm::FilteringAbstractLazy::setFilter);
    static_cast<void (orm::FilteringAbstractLazy::*)(const orm::Filters &, std::initializer_list<orm::FilterVariant>)>(&orm::FilteringAbstractLazy::setFilter);
    static_cast<void (orm::FilteringAbstractLazy::*)(const orm::Filters &, orm::FilterVariant)>(&orm::FilteringAbstractLazy::setFilter);
    static_cast<void (orm::FilteringAbstractLazy::*)(const orm::FilterVariant &)>(&orm::FilteringAbstractLazy::setFilterForReserved);
    static_cast<void (orm::FilteringAbstractLazy::*)(const std::initializer_list<std::pair<orm::Filters, orm::FilterVariant>> &)>(&orm::FilteringAbstractLazy::setFilterForReserved);

    static_cast<void (orm::WhereFilter::*)(std::vector<Value>)>(&orm::WhereFilter::append);
    static_cast<void (orm::WhereFilter::*)(std::initializer_list<std::variant<std::vector<Value>, Value>>)>(&orm::WhereFilter::append);
    static_cast<void (orm::WhereFilter::*)(std::vector<orm::WhereFilter>)>(&orm::WhereFilter::append);

    static_cast<orm::LazyOrm & (orm::JoinAbstract::*)(const enum orm::Primary &)>(&orm::JoinAbstract::operator[]);
    static_cast<std::vector<orm::Joined> & (orm::JoinAbstract::*)(const enum orm::Joins &)>(&orm::JoinAbstract::operator[]);

    static_cast<std::string (orm::LazyTransaction::*)(const orm::LazyTransaction::DBMS_TYPE &) const>(&orm::LazyTransaction::queryString);
    static_cast<std::string (orm::LazyTransaction::*)() const>(&orm::LazyTransaction::queryString);
    static_cast<std::string (orm::LazyTransaction::*)(const orm::LazyTransaction::DBMS_TYPE &) const>(&orm::LazyTransaction::queryStringWithoutBegining);
    static_cast<std::string (orm::LazyTransaction::*)() const>(&orm::LazyTransaction::queryStringWithoutBegining);

    static_cast<void (orm::Result::*)(const std::vector<std::string> &)>(&orm::Result::setColumnNames);
    static_cast<void (orm::Result::*)(std::shared_ptr<std::vector<std::string>>)>(&orm::Result::setColumnNames);
    static_cast<Value (orm::ResultRow::*)(const std::string, const Value) const>(&orm::ResultRow::value);
    static_cast<Value (orm::ResultRow::*)(unsigned long long) const>(&orm::ResultRow::value);

    static_cast<bool (Value::*)(std::monostate)>(&Value::operator==);
    static_cast<bool (Value::*)(std::string)>(&Value::operator==);
    static_cast<bool (Value::*)(const char *)>(&Value::operator==);
    static_cast<bool (Value::*)(unsigned long long)>(&Value::operator==);
    static_cast<bool (Value::*)(long long)>(&Value::operator==);
    static_cast<bool (Value::*)(long double)>(&Value::operator==);
    static_cast<bool (Value::*)(bool)>(&Value::operator==);
    static_cast<bool (Value::*)(orm::BlobType)>(&Value::operator==);
});

// 4. Existing consumer brace and function forms compile in template-checked expressions.
static_assert(requires(orm::AbstractLazy &q, orm::WhereFilter &wf, orm::HavingFilter &hf,
                       orm::FilteringAbstractLazy &flt, orm::JoinMariadb &join,
                       orm::TransactionSqlite &tx, orm::Result &res, orm::ResultRow &row) {
    q.setProperties({"a"});
    q.setProperties({"a", "b"});
    q.setProperties({"a", "b", "c"});
    q.setProperties({std::string("a"), std::string("b")});
    q.setProperties(std::vector<std::string>{"a", "b"});
    q.setProperties({{"a", "b"}});
    q.setProperties({{"a", "b"}, {"c", "d"}});
    q.setProperties({{"a", 0}});
    q.setProperties({{"a", {}}});
    q.setProperties({{std::string("a"), std::string("b")}});
    q.setProperties({{Value("a"), Value(1)}});
    q.setProperties({{{"a", "b"}}});
    q.setProperties({{{"a", 1}}, {{"a", 2}}});
    q.setProperties({std::pair<Value, Value>{"a", "b"}});
    q.setProperties({Row{{"a", "b"}}});
    q.setProperties(Batch{});

    orm::WhereFilter{"id > 0"};
    orm::WhereFilter(std::string("id > 0"));
    orm::WhereFilter(Value("id > 0"));
    orm::WhereFilter{"a", "=", "b"};
    orm::WhereFilter{"a", "=", 1};
    orm::WhereFilter{std::string("a"), std::string("="), std::string("b")};
    orm::WhereFilter{Value("a"), Value("="), Value(1)};
    orm::WhereFilter{{"a", "=", 1}};
    orm::WhereFilter{{std::string("a"), std::string("="), std::string("b")}};
    orm::WhereFilter(std::vector<Value>{"a", "=", 1});
    orm::WhereFilter(std::vector<orm::WhereFilter>{});
    wf.append({"a", "=", 1});
    wf.append({std::string("a"), std::string("="), std::string("b")});
    wf.append(std::vector<Value>{"a", "=", 1});
    wf.append(std::vector<orm::WhereFilter>{});

    orm::HavingFilter{"COUNT(*) > 1"};
    orm::HavingFilter{std::string("COUNT(*) > 1")};
    orm::HavingFilter{{"[func]COUNT(*)", ">", 2}};
    hf = orm::HavingFilter{{"[func]COUNT(*)", ">", 2}};

    flt[orm::ORDERBY] = {{"name"}};
    flt[orm::LIMIT] = "10";
    flt.setFilter(orm::ORDERBY, {"name", "age"});
    flt.setFilter(orm::LIMIT, {10, 5});

    join[orm::Primary] = q;
    join[orm::Joins] = {{orm::LeftJoin, q, "user_id", "id"}};
    join[orm::Joins].emplace_back(orm::InnerJoin, q, "user_id", "id");

    tx.append(q);
    res.push_back(row);
    res.emplace_back(row);
    row.insert("id", 1);
});

TEST_CASE("JSON-like and function-based APIs agree across core SQL operations", "[compat][json][api]")
{
    // SELECT & SELECT_DISTINCT
    {
        orm::MariadbLazy jsonStyle, fnStyle;
        jsonStyle[orm::SELECT] = "users";
        jsonStyle << "id" << "name";
        fnStyle.setQueryType(orm::SELECT);
        fnStyle.setTabeName("users");
        fnStyle.setProperties(std::vector<std::string>{"id", "name"});
        REQUIRE(jsonStyle.queryString() == fnStyle.queryString());
        REQUIRE(jsonStyle.buildParameterized().sql == fnStyle.buildParameterized().sql);

        jsonStyle[orm::SELECT_DISTINCT] = "users";
        fnStyle.enableDistinctSelect(true);
        REQUIRE(jsonStyle.queryString() == "SELECT DISTINCT `id`,`name` FROM users;");
        REQUIRE(jsonStyle.queryString() == fnStyle.queryString());
    }

    // INSERT & INSERT_IGNORE (including integer literal 0 pair disambiguation)
    {
        orm::PostgreLazy jsonStyle, fnStyle;
        jsonStyle[orm::INSERT] = "users";
        jsonStyle["name"] = "Lee";
        jsonStyle["score"] = 0;
        fnStyle.setQueryType(orm::INSERT);
        fnStyle.setTabeName("users");
        fnStyle.setProperties({{"score", 0}});
        fnStyle.setProperty("name", "Lee");
        REQUIRE(jsonStyle.queryString() == R"(INSERT INTO users ("name","score") VALUES ('Lee','0') ;)");
        REQUIRE(jsonStyle.queryString() == fnStyle.queryString());
        const auto bound = fnStyle.buildParameterized();
        REQUIRE(bound.sql == R"(INSERT INTO users ("name","score") VALUES ($1,$2) ;)");
        REQUIRE(bound.params.size() == 2);
        REQUIRE(bound.params[1].typeName() == "int");
        REQUIRE(bound.params[1].toLongLong() == 0);

        jsonStyle[orm::INSERT_IGNORE] = "users";
        fnStyle.setQueryType(orm::INSERT_IGNORE);
        REQUIRE(jsonStyle.queryString() == fnStyle.queryString());
        REQUIRE(jsonStyle.buildParameterized().sql == fnStyle.buildParameterized().sql);
    }

    // BULK_INSERT (including 1-row 1-pair braced batch)
    {
        orm::SqliteLazy jsonStyle, fnStyle;
        jsonStyle[orm::BULK_INSERT] = "users";
        jsonStyle.setProperties({{{"id", 1}, {"name", "a"}}, {{"id", 2}, {"name", "b"}}});
        Batch rows{{{"id", 1}, {"name", "a"}}, {{"id", 2}, {"name", "b"}}};
        fnStyle.setQueryType(orm::BULK_INSERT);
        fnStyle.setTabeName("users");
        fnStyle.setProperties(rows);
        REQUIRE(jsonStyle.queryString() == fnStyle.queryString());
        REQUIRE(jsonStyle.buildParameterized().sql == fnStyle.buildParameterized().sql);

        jsonStyle.setProperties({{{"name", "only"}}});
        REQUIRE(jsonStyle.properties().empty());
        REQUIRE(jsonStyle.batchProperties().size() == 1);
        REQUIRE(jsonStyle.queryString() == "INSERT INTO users (`name`) VALUES ('only') ;");
    }

    // UPDATE & DELETE
    {
        orm::MariadbLazy jsonStyle, fnStyle;
        jsonStyle[orm::UPDATE] = "users";
        jsonStyle["name"] = "Lee";
        jsonStyle[orm::WHERE] = {{"id", 1}};
        fnStyle.setQueryType(orm::UPDATE);
        fnStyle.setTabeName("users");
        fnStyle.setProperty("name", "Lee");
        fnStyle.setNestedWhere(orm::WhereFilter(std::vector<Value>{"id", 1}));
        REQUIRE(jsonStyle.queryString() == fnStyle.queryString());
        REQUIRE(jsonStyle.buildParameterized().sql == fnStyle.buildParameterized().sql);

        jsonStyle[orm::DELETE] = "users";
        fnStyle.setQueryType(orm::DELETE);
        REQUIRE(jsonStyle.queryString() == fnStyle.queryString());
        REQUIRE(jsonStyle.buildParameterized().sql == fnStyle.buildParameterized().sql);
    }

    // BULK_UPDATE
    {
        orm::PostgreLazy jsonStyle, fnStyle;
        jsonStyle[orm::BULK_UPDATE] = "users";
        jsonStyle[orm::PrimaryKey] = "id";
        jsonStyle.setProperties({{{"id", 1}, {"name", "a"}}, {{"id", 2}, {"name", "b"}}});
        jsonStyle[orm::WHERE] = {{"active", true}};

        fnStyle.setQueryType(orm::BULK_UPDATE);
        fnStyle.setTabeName("users");
        fnStyle.setPrimaryKey("id");
        fnStyle.setProperties(Batch{{{"id", 1}, {"name", "a"}}, {{"id", 2}, {"name", "b"}}});
        fnStyle.setNestedWhere(orm::WhereFilter(std::vector<Value>{"active", true}));
        REQUIRE(jsonStyle.queryString() == fnStyle.queryString());
        REQUIRE(jsonStyle.buildParameterized().sql == fnStyle.buildParameterized().sql);
    }

    // WHERE, HAVING, GROUP BY, ORDER BY, LIMIT
    {
        orm::MariadbLazy jsonStyle, fnStyle;
        jsonStyle[orm::SELECT] = "orders";
        jsonStyle << "customer_id";
        jsonStyle[orm::WHERE] = {{"status", "paid"}, {"AND"}, {"total", ">", 10}};
        jsonStyle[orm::GROUPBY] = {{"customer_id"}};
        jsonStyle[orm::Having::HAVING] = {{"[func]COUNT(*)", ">", 2}};
        jsonStyle[orm::ORDERBY_DESC] = "customer_id";
        jsonStyle[orm::LIMIT] = {{10, 5}};

        fnStyle.setQueryType(orm::SELECT);
        fnStyle.setTabeName("orders");
        fnStyle.setProperties(std::vector<std::string>{"customer_id"});
        orm::WhereFilter wf;
        wf.append({"status", "paid"});
        wf.append({"AND"});
        wf.append({"total", ">", 10});
        fnStyle.setNestedWhere(wf);
        orm::HavingFilter hf;
        hf.append({"[func]COUNT(*)", ">", 2});
        fnStyle.setNestedHaving(hf);
        orm::MariadbFilteringLazy filters;
        filters.setFilter(orm::GROUPBY, {"customer_id"});
        filters.setFilter(orm::ORDERBY_DESC, "customer_id");
        filters.setFilter(orm::LIMIT, {10, 5});
        fnStyle.setFilter(filters);

        REQUIRE(jsonStyle.queryString() == fnStyle.queryString());
        REQUIRE(jsonStyle.buildParameterized().sql == fnStyle.buildParameterized().sql);
        REQUIRE(jsonStyle.buildParameterized().params == fnStyle.buildParameterized().params);
    }

    // COUNT & CONTAINS & COUNT_PROPS
    {
        orm::PostgreLazy jsonStyle, fnStyle;
        jsonStyle[orm::COUNT] = "users";
        jsonStyle[orm::WHERE] = {{"active", true}};
        fnStyle.setQueryType(orm::COUNT);
        fnStyle.setTabeName("users");
        fnStyle.setNestedWhere(orm::WhereFilter(std::vector<Value>{"active", true}));
        REQUIRE(jsonStyle.queryString() == fnStyle.queryString());
        REQUIRE(jsonStyle.buildParameterized().sql == fnStyle.buildParameterized().sql);

        jsonStyle[orm::CONTAINS] = "users";
        fnStyle.setQueryType(orm::CONTAINS);
        REQUIRE(jsonStyle.queryString() == fnStyle.queryString());
        REQUIRE(jsonStyle.buildParameterized().sql == fnStyle.buildParameterized().sql);

        orm::MariadbLazy cJson, cFn;
        cJson[orm::SELECT] = "users";
        cJson[orm::COUNT_PROPS] = {"*", "[DISTINCT]email"};
        cFn.setQueryType(orm::SELECT);
        cFn.setTabeName("users");
        cFn.setCountType({"*", "[DISTINCT]email"});
        REQUIRE(cJson.queryString() == cFn.queryString());
    }

    // RAW_QUERY & Parameterized
    {
        orm::SqliteLazy jsonStyle, fnStyle;
        jsonStyle[orm::RAW_QUERY] = "SELECT ?, ?;";
        jsonStyle << "a" << orm::pair{"b", 42};
        fnStyle.setQueryType(orm::RAW_QUERY);
        fnStyle.setTabeName("SELECT ?, ?;");
        fnStyle.setProperties(std::vector<std::string>{"a"});
        fnStyle.setProperty("b", 42);
        REQUIRE(jsonStyle.queryString() == fnStyle.queryString());
        REQUIRE(jsonStyle.buildParameterized().sql == fnStyle.buildParameterized().sql);
        REQUIRE(jsonStyle.buildParameterized().params == fnStyle.buildParameterized().params);
    }
}

TEST_CASE("Polymorphic base interfaces, conversions, joins, transactions and results preserve legacy semantics", "[compat][polymorphic]")
{
    // Derived query builders driven through AbstractLazy&
    orm::MariadbLazy maria;
    orm::PostgreLazy postgre;
    orm::SqliteLazy sqlite;
    orm::LazyOrm generic;

    for (orm::AbstractLazy *builder : std::vector<orm::AbstractLazy *>{&maria, &postgre, &sqlite}) {
        builder->setQueryType(orm::SELECT);
        builder->setTabeName("items");
        builder->setProperties({"id", "name"});
        builder->setNestedWhere(orm::WhereFilter("id > 0"));
        REQUIRE_FALSE(builder->queryString().empty());
        REQUIRE(builder->query_with_trim_consecutive_spaces() == builder->queryString());
        REQUIRE_FALSE(builder->buildParameterized().sql.empty());
    }
    orm::AbstractLazy &genericRef = generic;
    genericRef = maria;
    REQUIRE(genericRef.queryString().empty());
    REQUIRE(genericRef.query_with_trim_consecutive_spaces().empty());
    REQUIRE(genericRef.buildParameterized().sql.empty());
    REQUIRE(generic.queryString(orm::LazyOrm::MariaDB) == maria.queryString());
    REQUIRE(generic.buildParameterized(orm::LazyOrm::Postgres).sql == postgre.buildParameterized().sql);

    // Cross-dialect conversions and appendFilter through FilteringAbstractLazy&
    orm::MariadbFilteringLazy mFilter;
    orm::FilteringAbstractLazy &baseFilter = mFilter;
    baseFilter[orm::ORDERBY] = {{"id"}};
    Value extra = "name[DESC]";
    baseFilter.appendFilter(orm::ORDERBY, extra);
    REQUIRE(baseFilter.orderByString() == " ORDER BY `id`,`name` DESC ");

    orm::PostgreFilteringLazy pFilter(baseFilter);
    REQUIRE(pFilter.orderbyString() == R"( ORDER BY "id","name" DESC )");
    orm::FilteringLazy genericFilter(baseFilter);
    REQUIRE(genericFilter.orderbyString().empty());

    // WhereFilter & HavingFilter polymorphic behavior
    orm::HavingFilter hf("COUNT(*) > 1");
    orm::WhereFilter &wfRef = hf;
    REQUIRE(wfRef.toString() == " HAVING COUNT(*) > 1 ");
    orm::WhereFilterPostgre wfp(orm::WhereFilter({{"age", ">", 18}}));
    REQUIRE(wfp.toString() == R"( WHERE ("age" > '18') )");

    // Joins through JoinAbstract&
    orm::MariadbLazy users("users", orm::SELECT);
    users << "name";
    orm::MariadbLazy orders("orders", orm::SELECT);
    orders << "total";
    orm::JoinMariadb joinImpl;
    orm::JoinAbstract &joinBase = joinImpl;
    joinBase[orm::Primary] = users;
    joinBase[orm::Joins] = {{orm::LeftJoin, orders, "user_id", "id"}};
    REQUIRE(joinBase.primaryOne().tabeName() == "users");
    REQUIRE_FALSE(joinBase.queryString().empty());
    REQUIRE(joinBase.query_with_trim_consecutive_spaces() == joinBase.queryString());

    // Transactions through Transaction& and cross-dialect copy
    orm::TransactionSqlite txSqlite({users});
    orm::Transaction &txBase = txSqlite;
    REQUIRE(txBase.queries().size() == 1);
    REQUIRE(txBase.queryString() == "BEGIN TRANSACTION; SELECT `name` FROM users; COMMIT;");
    orm::TransactionMariadb txMaria(txBase);
    REQUIRE(txMaria.queryString() == "START TRANSACTION; SELECT `name` FROM users; COMMIT;");
    orm::LazyTransaction txGeneric({users});
    REQUIRE(txGeneric.queryString().empty());
    REQUIRE(txGeneric.queryString(orm::LazyTransaction::Postgres) ==
            "BEGIN TRANSACTION; SELECT \"name\" FROM users; COMMIT TRANSACTION;");

    // Result and ResultRow access patterns
    orm::Result res;
    res.setQueryState(orm::QuerySuccess);
    res.setColumnNames({"id", "name"});
    orm::ResultRow row;
    row.insert("id", 7);
    row.insert("name", "Lee");
    res.push_back(std::move(row));
    REQUIRE((res[0]["name"] == "Lee"));
    REQUIRE((res.at(0).at(0) == 7LL));
    REQUIRE((res.at(0).value("missing", "fallback") == "fallback"));
    REQUIRE((res.value(0).value(1ULL) == "Lee"));
    REQUIRE(res.value(99).empty());
    REQUIRE_THROWS_AS(res.at(99), std::out_of_range);
}

TEST_CASE("Table-name API aliases share state and preserve generated SQL and composition",
          "[contract][table_name]")
{
    orm::MariadbLazy primary;
    primary.setQueryType(orm::SELECT);
    primary.setTableName("users");
    primary << "id" << "name";
    REQUIRE(primary.tableName() == "users");
    REQUIRE(primary.tabeName() == "users");

    orm::MariadbLazy legacy;
    legacy.setQueryType(orm::SELECT);
    legacy.setTabeName("users");
    legacy << "id" << "name";
    REQUIRE(legacy.tableName() == "users");
    REQUIRE(legacy.tabeName() == "users");

    REQUIRE(primary.queryString() == "SELECT `id`,`name` FROM users;");
    REQUIRE(legacy.queryString() == primary.queryString());
    REQUIRE(legacy.buildParameterized().sql == primary.buildParameterized().sql);
    REQUIRE(legacy.buildParameterized().params == primary.buildParameterized().params);

    // Mutating through either spelling updates the same state.
    primary.setTabeName("accounts");
    REQUIRE(primary.tableName() == "accounts");
    REQUIRE(primary.tabeName() == "accounts");
    primary.setTableName("members");
    REQUIRE(primary.tableName() == "members");
    REQUIRE(primary.tabeName() == "members");

    // Copy construction, assignment, and query composition preserve the table name.
    orm::PostgreLazy copied(primary);
    REQUIRE(copied.tableName() == "members");
    REQUIRE(copied.tabeName() == "members");
    REQUIRE(copied.queryString() == R"(SELECT "id","name" FROM members;)");

    orm::SqliteLazy assigned;
    assigned = primary;
    REQUIRE(assigned.tableName() == "members");
    REQUIRE(assigned.tabeName() == "members");
    REQUIRE(assigned.queryString() == "SELECT `id`,`name` FROM members;");

    orm::MariadbLazy orders("orders", orm::SELECT);
    orders << "total";
    orm::JoinMariadb join;
    join[orm::Primary] = primary;
    join[orm::Joins] = {{orm::LeftJoin, orders, "member_id", "id"}};
    REQUIRE(join.primaryOne().tableName() == "members");
    REQUIRE(join.queryString().find("FROM `members`") != std::string::npos);
}
