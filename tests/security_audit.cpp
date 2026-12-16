#include "query_builder_checks.h"
#include "DbList.h"
#include "JoinMariadb.h"
#include "LazyOrm.h"
#include "LazyTransaction.h"
#include "TransactionMariadb.h"
#include "TransactionPostgre.h"
#include "TransactionSqlite.h"

#include <catch2/catch_all.hpp>
#include <string>
#include <vector>

namespace orm = LazyOrm;
using Value = orm::DbVariant;
using Batch = std::list<std::map<Value, Value>>;

namespace {

template<class Query>
void requireRejectedEverywhere(const Query &query)
{
    REQUIRE(query.queryString().empty());
    REQUIRE(query.query_with_trim_consecutive_spaces().empty());
    const auto bound = query.buildParameterized();
    REQUIRE(bound.sql.empty());
    REQUIRE(bound.params.empty());
}

} // namespace

TEST_CASE("String values cannot break out via backslashes, quotes, or embedded NUL bytes", "[security][values]")
{
    const std::string payloadA = R"('; DROP TABLE users;--)";
    const std::string payloadB = R"(a\'; DROP TABLE users;--)";
    const std::string trailingBs = R"(abc\)";
    const std::string embeddedNull("abc\0; DROP", 10);

    // MariaDB escapes \, ', and \0 inside single-quoted literals.
    {
        orm::MariadbLazy jsonQ, fnQ;
        jsonQ[orm::INSERT] = "users";
        jsonQ["a"] = payloadA;
        jsonQ["b"] = payloadB;
        jsonQ["c"] = trailingBs;
        jsonQ["d"] = embeddedNull;

        fnQ.setQueryType(orm::INSERT);
        fnQ.setTabeName("users");
        fnQ.setProperties({{"a", payloadA}, {"b", payloadB}, {"c", trailingBs}, {"d", embeddedNull}});

        const std::string expectedSql =
            std::string("INSERT INTO users (`a`,`b`,`c`,`d`) VALUES ('\\'; DROP TABLE users;--','a\\\\\\'; DROP TABLE users;--','abc\\\\','abc\\0; DROP') ;");
        REQUIRE(jsonQ.queryString() == expectedSql);
        REQUIRE(fnQ.queryString() == expectedSql);

        const auto bound = jsonQ.buildParameterized();
        REQUIRE(bound.sql == "INSERT INTO users (`a`,`b`,`c`,`d`) VALUES (?,?,?,?) ;");
        REQUIRE(bound.params.size() == 4);
        REQUIRE(bound.params[0].toString() == payloadA);
        REQUIRE(bound.params[1].toString() == payloadB);
        REQUIRE(bound.params[2].toString() == trailingBs);
        REQUIRE(bound.params[3].toString() == embeddedNull);
    }

    // PostgreSQL and SQLite double single quotes, preserve literal backslashes, and reject NUL in regular SQL.
    for (auto dbms : {orm::LazyOrm::Postgres, orm::LazyOrm::Sqlite3}) {
        const bool pg = dbms == orm::LazyOrm::Postgres;
        orm::LazyOrm q;
        q[orm::SELECT] = "users";
        q << "id";
        q[orm::WHERE] = {
            {"a", payloadA},
            {"AND"},
            {"b", payloadB},
            {"AND"},
            {"c", trailingBs},
            {"AND"},
            {"d", "IN", orm::DbList({payloadA, trailingBs})}
        };
        const std::string expectedRegular = QueryBuilderChecks::dialectSql(
            "SELECT `id` FROM users WHERE ((`a` = '''; DROP TABLE users;--') AND (`b` = 'a\\''; DROP TABLE users;--') AND (`c` = 'abc\\') AND (`d` IN ('''; DROP TABLE users;--','abc\\'))) ;",
            pg);
        REQUIRE(q.queryString(dbms) == expectedRegular);

        const auto bound = q.buildParameterized(dbms);
        REQUIRE(bound.sql == QueryBuilderChecks::dialectSql(
            "SELECT `id` FROM users WHERE ((`a` = ?) AND (`b` = ?) AND (`c` = ?) AND (`d` IN (?,?))) ;", pg, true));
        REQUIRE(bound.params == std::vector<Value>{payloadA, payloadB, trailingBs, payloadA, trailingBs});

        // Embedded NUL in regular SQL is rejected on PostgreSQL and SQLite (while bound in ParameterizedQuery).
        orm::LazyOrm nulQuery;
        nulQuery[orm::INSERT] = "users";
        nulQuery["a"] = embeddedNull;
        REQUIRE(nulQuery.queryString(dbms).empty());
        const auto nulBound = nulQuery.buildParameterized(dbms);
        REQUIRE(nulBound.sql == QueryBuilderChecks::dialectSql("INSERT INTO users (`a`) VALUES (?) ;", pg, true));
        REQUIRE(nulBound.params.size() == 1);
        REQUIRE(nulBound.params[0].toString() == embeddedNull);
    }

    // BULK_UPDATE and RAW_QUERY share dialect-specific value escaping.
    {
        orm::PostgreLazy pgBulk("items", orm::BULK_UPDATE);
        pgBulk[orm::PrimaryKey] = "id";
        pgBulk.setProperties({{{"id", 1}, {"title", payloadB}}});
        REQUIRE(pgBulk.queryString().find("'a\\''; DROP TABLE users;--'") != std::string::npos);

        orm::SqliteLazy sqRaw;
        sqRaw[orm::RAW_QUERY] = "SELECT ?, ?;";
        sqRaw << payloadA << trailingBs;
        REQUIRE(sqRaw.queryString() == "SELECT '''; DROP TABLE users;--', 'abc\\';");

        orm::MariadbLazy maRaw;
        maRaw[orm::RAW_QUERY] = "SELECT ?, ?;";
        maRaw["p1"] = trailingBs;
        maRaw["p2"] = embeddedNull;
        REQUIRE(maRaw.queryString() == std::string("SELECT 'abc\\\\', 'abc\\0; DROP';"));
    }
}

TEST_CASE("Table names, RETURNING keys, and identifiers resist injection and escape quote delimiters", "[security][identifiers]")
{
    // Malicious table names are rejected in both regular and parameterized paths across all dialects.
    for (const std::string &badTable : {
             std::string(""),
             std::string("   "),
             std::string("users; DROP TABLE users;--"),
             std::string("users WHERE 1=1"),
             std::string("public..users"),
             std::string("users` ; --"),
             std::string("users\" ; --"),
             std::string("users\0extra", 11)}) {
        CAPTURE(badTable);
        for (const auto type : {orm::SELECT, orm::INSERT, orm::UPDATE, orm::DELETE, orm::COUNT, orm::CONTAINS, orm::BULK_INSERT}) {
            orm::PostgreLazy pg(badTable, type);
            orm::MariadbLazy ma(badTable, type);
            orm::SqliteLazy sq(badTable, type);
            if (type == orm::SELECT) {
                pg << "id"; ma << "id"; sq << "id";
            } else if (type == orm::INSERT || type == orm::UPDATE) {
                pg["a"] = 1; ma["a"] = 1; sq["a"] = 1;
            } else if (type == orm::BULK_INSERT) {
                const Batch rows{{{"a", 1}}};
                pg.setProperties(rows); ma.setProperties(rows); sq.setProperties(rows);
            }
            requireRejectedEverywhere(pg);
            requireRejectedEverywhere(ma);
            requireRejectedEverywhere(sq);
        }
    }

    // PostgreSQL RETURNING PrimaryKey must be a safe identifier.
    for (const auto type : {orm::INSERT, orm::INSERT_IGNORE}) {
        orm::PostgreLazy pg("users", type);
        pg["name"] = "Lee";
        pg[orm::PrimaryKey] = "id; DROP TABLE users;--";
        requireRejectedEverywhere(pg);
        pg.setPrimaryKey("id");
        REQUIRE_FALSE(pg.queryString().empty());
        REQUIRE_FALSE(pg.buildParameterized().sql.empty());
    }

    // Embedded backticks/double-quotes in column names, UniqueKeys, ORDER BY, GROUP BY, and COUNT are escaped.
    {
        orm::MariadbLazy ma("users", orm::INSERT);
        ma["col`; DROP TABLE users;--"] = 1;
        REQUIRE(ma.queryString() == "INSERT INTO users (`col``; DROP TABLE users;--`) VALUES ('1') ;");
        REQUIRE(ma.buildParameterized().sql == "INSERT INTO users (`col``; DROP TABLE users;--`) VALUES (?) ;");

        orm::PostgreLazy pg("users", orm::INSERT_UPDATE);
        pg["col\"; DROP TABLE users;--"] = 1;
        pg["[update]col\"; DROP TABLE users;--"] = 2;
        pg[orm::UniqueKeys] = {"uk\"; DROP TABLE users;--"};
        REQUIRE(pg.queryString() ==
            R"(INSERT INTO users ("col""; DROP TABLE users;--") VALUES ('1') ON CONFLICT ("uk""; DROP TABLE users;--") DO UPDATE SET "col""; DROP TABLE users;--"='2';)");
        REQUIRE(pg.buildParameterized().sql ==
            R"(INSERT INTO users ("col""; DROP TABLE users;--") VALUES ($1) ON CONFLICT ("uk""; DROP TABLE users;--") DO UPDATE SET "col""; DROP TABLE users;--"=$2;)");
    }

    // Projection aliases cannot break out of quotes; [no']/[func] markers are rejected in INSERT/UPDATE/BULK_INSERT keys.
    {
        orm::MariadbLazy sel("users", orm::SELECT);
        sel << "age as 'age2'; DROP TABLE users;--";
        REQUIRE(sel.queryString() == "SELECT `age` as '\\'age2\\'; DROP TABLE users;--' FROM users;");
        REQUIRE(sel.buildParameterized().sql == "SELECT `age` as '\\'age2\\'; DROP TABLE users;--' FROM users;");

        orm::PostgreLazy pgSel("users", orm::SELECT);
        pgSel << "age as \"age2\"; DROP TABLE users;--";
        REQUIRE(pgSel.queryString() == R"(SELECT "age" as """age2""; DROP TABLE users;--" FROM users;)");

        // [no']/[func] in INSERT/UPDATE/BULK_INSERT keys is quoted as an identifier, never unquoted raw SQL.
        orm::MariadbLazy ins("users", orm::INSERT);
        ins["[no']x) VALUES (1);--"] = 2;
        REQUIRE(ins.queryString() == "INSERT INTO users (`[no']x) VALUES (1);--`) VALUES ('2') ;");
        REQUIRE(ins.buildParameterized().sql == "INSERT INTO users (`[no']x) VALUES (1);--`) VALUES (?) ;");

        orm::PostgreLazy bulk("users", orm::BULK_INSERT);
        bulk.setProperties({{{"[no']x", 1}}, {{"[no']x", 2}}});
        REQUIRE(bulk.queryString() == R"(INSERT INTO users ("[no']x") VALUES ('1'),('2') ;)");
    }

    // Empty / whitespace / NUL identifiers and invalid markers are rejected across all paths.
    for (const std::string &badKey : {std::string(""), std::string("   "), std::string("[update]   "), std::string("a\0b", 3)}) {
        orm::MariadbLazy ins("users", orm::INSERT_UPDATE);
        ins[badKey] = 1;
        requireRejectedEverywhere(ins);
    }
    {
        orm::PostgreLazy badUk("users", orm::INSERT_UPDATE);
        badUk["id"] = 1;
        badUk["[update]id"] = 2;
        badUk.setUniqueKeys({""});
        requireRejectedEverywhere(badUk);
    }
}

TEST_CASE("WHERE and HAVING reject injected operators, bad BETWEEN connectives, and extra arity tokens", "[security][where][having]")
{
    const std::vector<std::vector<Value>> maliciousConditions{
        {"id", "= 1 OR 1=1;--", 1},
        {"id", "= $1 UNION SELECT 1--", 1},
        {"id", 123, 1},
        {"id", "BETWEEN", 1, "OR 1=1 OR", 2},
        {"id", "BETWEEN", 1, "; DROP TABLE users;--", 2},
        {"id", "=", 1, "OR 1=1"},
        {"id", "=", 1, "AND", 2, "OR 1=1"},
        {"id", "=", orm::DbList{1, 2}},
    };

    for (const auto &bad : maliciousConditions) {
        CAPTURE(bad.size());
        for (const bool useHaving : {false, true}) {
            orm::MariadbLazy ma("users", orm::SELECT);
            orm::PostgreLazy pg("users", orm::SELECT);
            orm::SqliteLazy sq("users", orm::SELECT);
            ma << "id"; pg << "id"; sq << "id";

            if (useHaving) {
                ma[orm::Having::HAVING] = {{{"id", ">", 0}}, {"AND"}, bad};
                pg.setNestedHaving(orm::HavingFilter{orm::HavingFilter{{"id", ">", 0}}, orm::HavingFilter{"AND"}, orm::HavingFilter(bad)});
                sq[orm::Having::HAVING].append(bad);
            } else {
                ma[orm::WHERE] = {{{"active", true}}, {"AND"}, bad};
                pg.setNestedWhere(orm::WhereFilter{orm::WhereFilter{{"active", true}}, orm::WhereFilter{"AND"}, orm::WhereFilter(bad)});
                sq[orm::WHERE].append(bad);
            }
            requireRejectedEverywhere(ma);
            requireRejectedEverywhere(pg);
            requireRejectedEverywhere(sq);
        }
    }

    // Valid extended operators and NOT BETWEEN ... AND ... remain supported.
    orm::PostgreLazy valid("users", orm::SELECT);
    valid << "id";
    valid[orm::WHERE] = {
        {"name", "NOT LIKE", "%bot%"},
        {"AND"},
        {"age", "NOT BETWEEN", 10, "AND", 20}
    };
    REQUIRE(valid.queryString() == R"(SELECT "id" FROM users WHERE (("name" NOT LIKE '%bot%') AND ("age" NOT BETWEEN '10' AND '20')) ;)");
    const auto bound = valid.buildParameterized();
    REQUIRE(bound.sql == R"(SELECT "id" FROM users WHERE (("name" NOT LIKE $1) AND ("age" NOT BETWEEN $2 AND $3)) ;)");
    REQUIRE(bound.params == std::vector<Value>{"%bot%", 10, 20});
}

TEST_CASE("LIMIT, ORDER BY, GROUP BY, JOIN, RAW_QUERY, and Transactions reject malformed or injected inputs", "[security][structural]")
{
    // Malicious LIMIT / OFFSET values are rejected on both rendering paths.
    for (const Value &badLimit : std::vector<Value>{
             Value("1; DROP TABLE users;--"),
             Value("1 UNION SELECT password FROM users"),
             Value("1 -- comment"),
             Value("1 /* comment */"),
             Value("1' OR '1'='1"),
             Value("(1 + 2"),
             Value(true),
             Value(1.5),
             Value(orm::DbList{1, 2})}) {
        orm::MariadbLazy ma("users", orm::SELECT);
        orm::PostgreLazy pg("users", orm::SELECT);
        orm::SqliteLazy sq("users", orm::SELECT);
        ma << "id"; pg << "id"; sq << "id";
        ma[orm::LIMIT] = badLimit;
        pg[orm::LIMIT] = badLimit;
        sq[orm::LIMIT] = badLimit;
        requireRejectedEverywhere(ma);
        requireRejectedEverywhere(pg);
        requireRejectedEverywhere(sq);
    }

    // Malformed / blank ORDER BY and GROUP BY values do not emit broken clauses.
    {
        orm::MariadbLazy ma("users", orm::SELECT);
        ma << "id";
        ma[orm::ORDERBY] = {{"", "   "}};
        REQUIRE(ma.queryString() == "SELECT `id` FROM users;");
        ma[orm::ORDERBY] = "[DESC]";
        requireRejectedEverywhere(ma);
        ma[orm::ORDERBY] = orm::FilterVariant{};
        ma[orm::GROUPBY] = "[func]   ";
        requireRejectedEverywhere(ma);
    }

    // JOIN rejects [no']/[no`] bypass and '*' as table or join column, and escapes alias quotes.
    {
        orm::LazyOrm u, o;
        u[orm::SELECT] = "[no']users; DROP TABLE users;--";
        u << "id";
        o[orm::SELECT] = "orders";
        o << "id";
        orm::JoinMariadb j;
        j[orm::Primary] = u;
        j[orm::Joins] = {{orm::LeftJoin, o, "user_id", "id"}};
        const std::string quotedBadTable = j.queryString();
        REQUIRE_FALSE(quotedBadTable.empty());
        REQUIRE(quotedBadTable.find("FROM `[no']users; DROP TABLE users;--`") != std::string::npos);

        for (const std::string &invalidTable : {
                 std::string(""),
                 std::string("*"),
                 std::string("app."),
                 std::string("app..users"),
                 std::string("users\0extra", 11)}) {
            CAPTURE(invalidTable);
            u[orm::SELECT] = invalidTable;
            j[orm::Primary] = u;
            REQUIRE(j.queryString().empty());
        }

        u[orm::SELECT] = "users";
        j[orm::Primary] = u;
        j[orm::Joins] = {{orm::LeftJoin, o, "[no']id) ON 1=1;--", "id"}};
        const std::string joinColQuoted = j.queryString();
        REQUIRE_FALSE(joinColQuoted.empty());
        REQUIRE(joinColQuoted.find("ON `users`.`id` = `orders`.`[no']id) ON 1=1;--`") != std::string::npos);

        j[orm::Joins] = {{orm::LeftJoin, o, "*", "id"}};
        REQUIRE(j.queryString().empty());

        j[orm::Joins] = {{orm::LeftJoin, o, std::string("a\0b", 3), "id"}};
        REQUIRE(j.queryString().empty());

        o[orm::SELECT] = "orders";
        o << "total as 't'; DROP TABLE users;--";
        j[orm::Joins] = {{orm::LeftJoin, o, "user_id", "id"}};
        const std::string jsql = j.queryString();
        REQUIRE_FALSE(jsql.empty());
        REQUIRE(jsql.find("`orders`.`total` as '\\'t\\'; DROP TABLE users;--'") != std::string::npos);
    }

    // RAW_QUERY rejects embedded NUL in SQL text.
    {
        orm::PostgreLazy raw;
        raw[orm::RAW_QUERY] = std::string("SELECT $1\0; DROP TABLE users;", 28);
        raw["a"] = 1;
        requireRejectedEverywhere(raw);
    }

    // Transactions fail as a whole when any child fails security validation.
    {
        orm::MariadbLazy valid("users", orm::INSERT);
        valid["name"] = "Lee";
        orm::MariadbLazy injected("users", orm::SELECT);
        injected << "id";
        injected[orm::WHERE] = {{"id", "= 1 OR 1=1;--", 1}};

        orm::TransactionMariadb txMaria({valid, injected});
        REQUIRE(txMaria.queryString().empty());
        REQUIRE(txMaria.queryStringWithoutBegining().empty());

        orm::TransactionPostgre txPg({valid, injected});
        REQUIRE(txPg.queryString().empty());
        REQUIRE(txPg.queryStringWithoutBegining().empty());

        orm::TransactionSqlite txSq({valid, injected});
        REQUIRE(txSq.queryString().empty());
        REQUIRE(txSq.queryStringWithoutBegining().empty());

        orm::LazyTransaction txGen({valid, injected});
        for (auto db : {orm::LazyTransaction::MariaDB, orm::LazyTransaction::Postgres, orm::LazyTransaction::Sqlite3}) {
            REQUIRE(txGen.queryString(db).empty());
            REQUIRE(txGen.queryStringWithoutBegining(db).empty());
        }
    }
}
