#include "query_builder_checks.h"
#include "DbList.h"
#include "JoinMariadb.h"
#include "LazyOrm.h"
#include "MariadbFilteringLazy.h"
#include "MariadbLazy.h"
#include "PostgreFilteringLazy.h"
#include "PostgreLazy.h"
#include "SqliteFilteringLazy.h"
#include "SqliteLazy.h"
#include <catch2/catch_all.hpp>
#include <list>
#include <map>
#include <string>
#include <vector>

namespace orm = LazyOrm;
using QueryBuilderChecks::dialectSql;
using QueryBuilderChecks::requireQuery;
using Value = orm::DbVariant;
using Row = std::map<Value, Value>;
using Batch = std::list<Row>;

TEST_CASE("AbstractLazy property overloads, duplicate keys, shorthand transitions, and snapshot getters",
          "[phase10_2][api][overloads]")
{
    // Homogeneous pair array template overloads: const char*[2] (including {} -> NULL),
    // std::string[2], and DbVariant[2], plus duplicate-key last-write-wins behavior.
    for (const auto dbms : {orm::LazyOrm::MariaDB, orm::LazyOrm::Postgres, orm::LazyOrm::Sqlite3}) {
        const bool pg = dbms == orm::LazyOrm::Postgres;
        orm::LazyOrm q;
        q[orm::INSERT] = "items";
        q.setProperties({{"a", "first"}, {"b", {}}});
        q.setProperties({{"a", "second"}});
        q.setProperties({{std::string("c"), std::string("3")}, {std::string("d"), std::string("4")}});
        q.setProperties({{Value("e"), Value(5)}, {Value("f"), Value(true)}});

        REQUIRE(q.queryString(dbms) == dialectSql(
            "INSERT INTO items (`a`,`b`,`c`,`d`,`e`,`f`) VALUES ('second',NULL,'3','4','5',true) ;", pg));
        const auto bound = q.buildParameterized(dbms);
        REQUIRE(bound.sql == dialectSql(
            "INSERT INTO items (`a`,`b`,`c`,`d`,`e`,`f`) VALUES (?,?,?,?,?,?) ;", pg, true));
        REQUIRE(bound.params.size() == 6);
        REQUIRE(bound.params[0].toString() == "second");
        REQUIRE(bound.params[1].typeName().empty());
        REQUIRE(bound.params[2].toString() == "3");
        REQUIRE(bound.params[3].toString() == "4");
        REQUIRE(bound.params[4].toLongLong() == 5);
        REQUIRE(bound.params[5].typeName() == "boolean");
        REQUIRE(bound.params[5].toBool());
    }

    // Batch replacement with empty Batch{} clears prior batchProperties.
    {
        orm::MariadbLazy batch("items", orm::BULK_INSERT);
        batch.setProperties({{{"id", 1}}, {{"id", 2}}});
        REQUIRE(batch.batchProperties().size() == 2);
        batch.setProperties(Batch{});
        REQUIRE(batch.batchProperties().empty());
        REQUIRE(batch.queryString().empty());
    }

    // Snapshot getters return independent copies, whereas subscripts mutate state in place.
    {
        orm::PostgreLazy q("users", orm::INSERT_UPDATE);
        q[orm::PrimaryKey] = "id";
        q[orm::UniqueKeys].push_back("email");
        q[orm::COUNT_PROPS].push_back("*");
        q["email"] = "a@b.c";
        q["[update]email"] = "x@y.z";

        auto pkCopy = q.primaryKey();
        pkCopy = "mutated_pk";
        REQUIRE(q.primaryKey() == "id");

        auto ukCopy = q.uniqueKeys();
        ukCopy.push_back("mutated_uk");
        REQUIRE(q.uniqueKeys() == std::vector<std::string>{"email"});

        auto propsCopy = q.properties();
        propsCopy["extra"] = 99;
        REQUIRE(q.properties().count("extra") == 0);

        auto wfCopy = q.whereFilter();
        wfCopy.append({"id", 99});
        REQUIRE(q.whereFilter().empty());

        auto hfCopy = q.havingFilter();
        hfCopy.append({"id", 98});
        REQUIRE(q.havingFilter().empty());
    }

    // Cross-dialect copy constructors transfer full state across builders.
    {
        orm::PostgreLazy src("users", orm::SELECT_DISTINCT);
        src << "id" << "name";
        src[orm::PrimaryKey] = "id";
        src[orm::UniqueKeys] = {"email"};
        src[orm::COUNT_PROPS] = {"*"};
        src[orm::WHERE] = {{"active", true}};
        src[orm::GROUPBY] = "id";
        src[orm::Having::HAVING] = {{"[func]COUNT(*)", ">", 1}};
        src[orm::ORDERBY_DESC] = "id";
        src[orm::LIMIT] = {{5, 2}};

        orm::MariadbLazy ma(src);
        orm::SqliteLazy sq(ma);
        orm::PostgreLazy pg(sq);
        orm::LazyOrm gen(pg);

        REQUIRE(ma.queryString() ==
                "SELECT DISTINCT `id`,`name`,COUNT(*) FROM users WHERE (`active` = true) GROUP BY `id` HAVING (COUNT(*) > '1') ORDER BY `id` DESC LIMIT 5 OFFSET 2 ;");
        REQUIRE(sq.queryString() == ma.queryString());
        REQUIRE(pg.queryString() == src.queryString());
        REQUIRE(gen.queryString(orm::LazyOrm::MariaDB) == ma.queryString());
        REQUIRE(gen.queryString(orm::LazyOrm::Postgres) == src.queryString());
        REQUIRE(gen.queryString(orm::LazyOrm::Sqlite3) == sq.queryString());
        REQUIRE(ma.primaryKey() == "id");
        REQUIRE(ma.uniqueKeys() == std::vector<std::string>{"email"});
    }
}

TEST_CASE("Full-stack SELECT_DISTINCT composes clauses, preserves parameter order, and fails closed on any invalid part",
          "[phase10_2][composition][select][parameterized]")
{
    const auto buildComposed = [](auto query) {
        query[orm::SELECT_DISTINCT] = "app.orders";
        query << "id -> order_id" << "note as 'note_label'" << "[func]COALESCE(tag, 'none')";
        query[orm::COUNT_PROPS] = {"*", "[DISTINCT]customer_id"};
        query[orm::WHERE] = {
            {{"deleted_at", std::monostate{}}, {"AND"}, {"customer_id", "IN", orm::DbList{10, 20}}},
            {"OR NOT"},
            {{"[func]LOWER(status)", "LIKE", "%hold%"}, {"AND"}, {"amount", "BETWEEN", 5, "AND", "[no']99"}}
        };
        query[orm::GROUPBY] = orm::FilterVariant(std::vector<Value>{"id", "[func]DATE(created_at)"});
        query[orm::Having::HAVING] = {
            {"[func]COUNT(*)", ">", 2},
            {"AND NOT"},
            {"[func]SUM(amount)", "BETWEEN", 10, "AND", 500}
        };
        query[orm::ORDERBY] = orm::FilterVariant(std::vector<Value>{"customer_id", "id[DESC]", "[func]COUNT(*)"});
        query[orm::LIMIT] = {{10, 5}};
        return query;
    };

    const auto maria = buildComposed(orm::MariadbLazy{});
    const auto postgre = buildComposed(orm::PostgreLazy{});
    const auto sqlite = buildComposed(orm::SqliteLazy{});

    const std::string expectedMariaSql =
        "SELECT DISTINCT COALESCE(tag, 'none'),`id` as 'order_id',`note` as 'note_label',COUNT(*),COUNT(DISTINCT `customer_id`) "
        "FROM app.orders "
        "WHERE (((`deleted_at` IS NULL) AND (`customer_id` IN (10,20))) OR NOT ((LOWER(status) LIKE '%hold%') AND (`amount` BETWEEN '5' AND 99))) "
        "GROUP BY `id`,DATE(created_at) "
        "HAVING ((COUNT(*) > '2') AND NOT (SUM(amount) BETWEEN '10' AND '500')) "
        "ORDER BY `customer_id`,`id` DESC,COUNT(*) "
        "LIMIT 10 OFFSET 5 ;";
    const std::string expectedMariaParamSql =
        "SELECT DISTINCT COALESCE(tag, 'none'),`id` as 'order_id',`note` as 'note_label',COUNT(*),COUNT(DISTINCT `customer_id`) "
        "FROM app.orders "
        "WHERE (((`deleted_at` IS NULL) AND (`customer_id` IN (?,?))) OR NOT ((LOWER(status) LIKE ?) AND (`amount` BETWEEN ? AND 99))) "
        "GROUP BY `id`,DATE(created_at) "
        "HAVING ((COUNT(*) > ?) AND NOT (SUM(amount) BETWEEN ? AND ?)) "
        "ORDER BY `customer_id`,`id` DESC,COUNT(*) "
        "LIMIT ? OFFSET ? ;";
    const std::string expectedPgSql =
        R"(SELECT DISTINCT COALESCE(tag, 'none'),"id" as "order_id","note" as "note_label",COUNT(*),COUNT(DISTINCT "customer_id") )"
        "FROM app.orders "
        R"(WHERE ((("deleted_at" IS NULL) AND ("customer_id" IN (10,20))) OR NOT ((LOWER(status) LIKE '%hold%') AND ("amount" BETWEEN '5' AND 99))) )"
        R"(GROUP BY "id",DATE(created_at) )"
        R"(HAVING ((COUNT(*) > '2') AND NOT (SUM(amount) BETWEEN '10' AND '500')) )"
        R"(ORDER BY "customer_id","id" DESC,COUNT(*) )"
        "LIMIT 10 OFFSET 5 ;";
    const std::string expectedPgParamSql =
        R"(SELECT DISTINCT COALESCE(tag, 'none'),"id" as "order_id","note" as "note_label",COUNT(*),COUNT(DISTINCT "customer_id") )"
        "FROM app.orders "
        R"(WHERE ((("deleted_at" IS NULL) AND ("customer_id" IN ($1,$2))) OR NOT ((LOWER(status) LIKE $3) AND ("amount" BETWEEN $4 AND 99))) )"
        R"(GROUP BY "id",DATE(created_at) )"
        R"(HAVING ((COUNT(*) > $5) AND NOT (SUM(amount) BETWEEN $6 AND $7)) )"
        R"(ORDER BY "customer_id","id" DESC,COUNT(*) )"
        "LIMIT $8 OFFSET $9 ;";

    // Parameter traversal order: WHERE -> HAVING -> LIMIT/OFFSET; [no'] binds no parameter.
    const std::vector<Value> expectedParams{10, 20, "%hold%", 5, 2, 10, 500, 10, 5};
    requireQuery(maria, false, expectedMariaSql, expectedMariaParamSql, expectedParams);
    requireQuery(sqlite, false, expectedMariaSql, expectedMariaParamSql, expectedParams);

    REQUIRE(postgre.queryString() == expectedPgSql);
    const auto pgBound = postgre.buildParameterized();
    REQUIRE(pgBound.sql == expectedPgParamSql);
    REQUIRE(pgBound.params.size() == expectedParams.size());
    for (std::size_t i = 0; i < expectedParams.size(); ++i) {
        REQUIRE(pgBound.params[i].typeName() == expectedParams[i].typeName());
        REQUIRE(pgBound.params[i].toString() == expectedParams[i].toString());
    }

    // Invalidating any single composed clause fails the whole query closed across all dialects.
    for (const int badPart : {0, 1, 2, 3, 4, 5}) {
        CAPTURE(badPart);
        auto broken = postgre;
        if (badPart == 0) broken[orm::WHERE].append({"x", "= 1 OR 1=1", 1});
        if (badPart == 1) broken[orm::Having::HAVING].append({"x", "= 1 OR 1=1", 1});
        if (badPart == 2) broken[orm::ORDERBY] = "[DESC]";
        if (badPart == 3) broken[orm::GROUPBY] = "[func]   ";
        if (badPart == 4) broken[orm::LIMIT] = "1; DROP TABLE users";
        if (badPart == 5) broken[orm::COUNT_PROPS].push_back("[DISTINCT]");
        REQUIRE(broken.queryString().empty());
        REQUIRE(broken.buildParameterized().sql.empty());
        REQUIRE(broken.buildParameterized().params.empty());
    }
}

TEST_CASE("Operation switching retains stored state and applies target operation rules",
          "[phase10_2][composition][state]")
{
    orm::MariadbLazy q("items", orm::SELECT);
    q << "id";
    q[orm::COUNT_PROPS] = {"*"};
    q[orm::WHERE] = {{"active", true}};
    q[orm::GROUPBY] = "id";
    q[orm::Having::HAVING] = {{"[func]COUNT(*)", ">", 1}};

    q.enableDistinctSelect(true);
    REQUIRE(q.queryType() == orm::SELECT_DISTINCT);
    REQUIRE(q.queryString() ==
            "SELECT DISTINCT `id`,COUNT(*) FROM items WHERE (`active` = true) GROUP BY `id` HAVING (COUNT(*) > '1') ;");

    // Switching to COUNT/CONTAINS keeps WHERE and ignores GROUP BY / HAVING / COUNT_PROPS.
    q.setQueryType(orm::COUNT);
    REQUIRE(q.queryString() == R"(SELECT COUNT(*) AS "count" FROM items WHERE (`active` = true) ;)");
    q.setQueryType(orm::CONTAINS);
    REQUIRE(q.queryString() ==
            R"(SELECT CASE WHEN COUNT(*) > 0 THEN TRUE ELSE FALSE END AS "contains" FROM items WHERE (`active` = true) ;)");

    // Switching to UPDATE fails closed while GROUP BY or HAVING remain populated, then succeeds when cleared.
    q.setQueryType(orm::UPDATE);
    REQUIRE(q.queryString().empty());
    q[orm::GROUPBY] = orm::FilterVariant{};
    REQUIRE(q.queryString().empty());
    q[orm::Having::HAVING].setWhereFilterVector({});
    REQUIRE(q.queryString() == "UPDATE items SET `id`='' WHERE (`active` = true) ;");

    // RAW_QUERY ignores prior COUNT_PROPS, and COUNT(*) inserted during RAW_QUERY stays in properties().
    orm::MariadbLazy raw("SELECT ?;", orm::RAW_QUERY);
    raw << "COUNT(*)";
    REQUIRE(raw[orm::COUNT_PROPS].empty());
    REQUIRE(raw.queryString() == "SELECT 'COUNT(*)';");
    raw[orm::SELECT] = "items";
    REQUIRE(raw.queryString() == "SELECT `COUNT(*)` FROM items;");

    // [update] keys only split under INSERT_UPDATE; INSERT treats them as literal column names.
    orm::SqliteLazy upsert("items", orm::INSERT_UPDATE);
    upsert[orm::UniqueKeys] = {"id"};
    upsert["id"] = 1;
    upsert["[update]name"] = "updated";
    REQUIRE(upsert.queryString() ==
            "INSERT INTO items (`id`) VALUES ('1') ON CONFLICT (`id`) DO UPDATE SET `name`='updated';");
    upsert.setQueryType(orm::INSERT);
    REQUIRE(upsert.queryString() ==
            "INSERT INTO items (`[update]name`,`id`) VALUES ('updated','1') ;");
}

TEST_CASE("BULK_UPDATE composes multi-row updates, schema-qualified tables, and complex WHERE per dialect",
          "[phase10_2][composition][bulk_update][parameterized]")
{
    const auto buildBulk = [](auto query) {
        query[orm::BULK_UPDATE] = "main.users";
        query[orm::PrimaryKey] = "id";
        query.setProperties({
            {{"id", 1}, {"name", "Alice"}, {"score", 10}},
            {{"id", 2}, {"name", "Bob"}, {"score", 20}},
        });
        query[orm::WHERE] = {
            {"deleted_at", std::monostate{}},
            {"AND"},
            {{"role", "IN", orm::DbList{"admin", "editor"}}, {"OR"}, {"score", ">=", 5}}
        };
        return query;
    };

    const auto ma = buildBulk(orm::MariadbLazy{});
    const auto pg = buildBulk(orm::PostgreLazy{});
    const auto sq = buildBulk(orm::SqliteLazy{});

    // SQLite schema-qualified table uses `main`.`users` in UPDATE, `users` in correlated subqueries,
    // and unqualified columns in WHERE on both regular and parameterized paths.
    const std::string sqRegular = sq.queryString();
    REQUIRE(sqRegular.find("DROP TABLE IF EXISTS temp.`lazyormtemp_main_users`;") == 0);
    REQUIRE(sqRegular.find("UPDATE `main`.`users` SET `name` = (SELECT u.`name` FROM `lazyormtemp_main_users` u WHERE u.`id` = `users`.`id`),`score` = (SELECT u.`score` FROM `lazyormtemp_main_users` u WHERE u.`id` = `users`.`id`) WHERE EXISTS (SELECT 1 FROM `lazyormtemp_main_users` u WHERE u.`id` = `users`.`id`) AND ((`deleted_at` IS NULL) AND ((`role` IN ('admin','editor')) OR (`score` >= '5'))) ;") != std::string::npos);

    const auto sqBound = sq.buildParameterized();
    REQUIRE(sqBound.sql.find("AND ((`deleted_at` IS NULL) AND ((`role` IN (?,?)) OR (`score` >= ?))) ;") != std::string::npos);
    REQUIRE(sqBound.params.size() == 9); // 2 rows * 3 cols + 3 WHERE params
    REQUIRE(sqBound.params[6].toString() == "admin");
    REQUIRE(sqBound.params[7].toString() == "editor");
    REQUIRE(sqBound.params[8].toLongLong() == 5);

    // MariaDB and PostgreSQL qualify WHERE columns with `t.` on both paths.
    REQUIRE(ma.queryString().find("WHERE ((t.`deleted_at` IS NULL) AND ((t.`role` IN ('admin','editor')) OR (t.`score` >= '5'))) ;") != std::string::npos);
    REQUIRE(ma.buildParameterized().params.size() == 9);
    REQUIRE(pg.queryString().find(R"(AND ((t."deleted_at" IS NULL) AND ((t."role" IN ('admin','editor')) OR (t."score" >= '5'))) ;)") != std::string::npos);
    REQUIRE(pg.buildParameterized().params.size() == 9);
}

TEST_CASE("Filter replacement, JoinMariadb child boundary, and WhereFilter/HavingFilter composition contracts",
          "[phase10_2][composition][filter][join]")
{
    // setFilter(dialectFilter) replaces all prior filter clauses and copies by value.
    {
        orm::PostgreLazy q("items", orm::SELECT);
        q << "id";
        q[orm::GROUPBY] = "old_group";
        q[orm::ORDERBY_DESC] = "old_order";
        q[orm::LIMIT] = 99;

        orm::PostgreFilteringLazy replacement;
        replacement[orm::ORDERBY_ASC] = "id";
        q.setFilter(replacement);
        replacement[orm::LIMIT] = 1; // Must not affect q after by-value copy.
        REQUIRE(q.queryString() == R"(SELECT "id" FROM items ORDER BY "id" ASC ;)");
    }

    // JoinMariadb consumes child table names and projections only, ignoring child filters and counts
    // (even invalid child LIMIT or child WHERE).
    {
        orm::LazyOrm users;
        users[orm::SELECT] = "users";
        users << "id";
        users[orm::COUNT_PROPS] = {"*"};
        users[orm::WHERE] = {{"broken", "= 1 OR 1=1", 1}};
        users[orm::LIMIT] = "bad limit";

        orm::LazyOrm orders;
        orders[orm::SELECT] = "orders";
        orders << "total";
        orders[orm::ORDERBY_DESC] = "total";

        orm::JoinMariadb join;
        join[orm::Primary] = users;
        join[orm::Joins] = {{orm::LeftJoin, orders, "user_id", "id"}};
        REQUIRE(join.queryString() ==
                "SELECT \n`users`.`id`, \n`orders`.`total` \nFROM `users` \n"
                "LEFT JOIN `orders` ON `users`.`id` = `orders`.`user_id` \n;");
    }

    // WhereFilter / HavingFilter runtime constructors, empty vector append, and slicing vs polymorphism.
    {
        orm::WhereFilter fromStrings{std::string("a"), std::string("="), std::string("b")};
        REQUIRE(fromStrings.toString() == " WHERE `a` = 'b' ");
        fromStrings.append(std::vector<orm::WhereFilter>{});
        REQUIRE(fromStrings.toString() == " WHERE `a` = 'b' ");

        orm::WhereFilter fromVariants{Value("a"), Value("="), Value(1)};
        REQUIRE(fromVariants.toString() == " WHERE `a` = '1' ");

        orm::HavingFilter hf{{"[func]COUNT(*)", ">", 2}};
        orm::WhereFilter &polyRef = hf;
        REQUIRE(polyRef.toString() == " HAVING (COUNT(*) > '2') ");

        // Value-slicing into WhereFilter adopts WhereFilter's " WHERE " prefix while preserving the tree.
        orm::WhereFilter sliced = hf;
        REQUIRE(sliced.toString() == " WHERE (COUNT(*) > '2') ");

        // HavingFilter::operator= appends and chains without replacing earlier conditions.
        orm::HavingFilter h1{{"a", 1}};
        orm::HavingFilter h2{{"b", 2}};
        orm::HavingFilter h3{{"c", 3}};
        h1 = h2 = h3;
        REQUIRE(h2.toString() == " HAVING (`b` = '2') AND (`c` = '3') ");
        REQUIRE(h1.toString() == " HAVING (`a` = '1') AND ((`b` = '2') AND (`c` = '3')) ");
    }
}
