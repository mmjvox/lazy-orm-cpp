#include "query_builder_checks.h"
#include "DbList.h"
#include "JoinMariadb.h"
#include "LazyOrm.h"
#include "LazyTransaction.h"
#include "TransactionMariadb.h"
#include "TransactionPostgre.h"
#include "TransactionSqlite.h"

#include <catch2/catch_all.hpp>
#include <optional>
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

// Simulates MariaDB's single-quoted string literal lexer in both default mode
// (backslashEscapes=true) and NO_BACKSLASH_ESCAPES mode (backslashEscapes=false).
// Returns std::nullopt if the token is unterminated, closes early, or has NUL.
std::optional<std::string> decodeMariaDbSingleQuotedLiteral(const std::string &literal,
                                                            bool backslashEscapes)
{
    if (literal.size() < 2 || literal.front() != '\'' || literal.back() != '\'') {
        return std::nullopt;
    }
    if (literal.find('\0') != std::string::npos) {
        return std::nullopt;
    }
    std::string decoded;
    size_t i = 1;
    const size_t end = literal.size();
    while (i < end) {
        const char ch = literal[i];
        if (backslashEscapes && ch == '\\') {
            if (i + 1 >= end) {
                return std::nullopt;
            }
            const char esc = literal[i + 1];
            switch (esc) {
            case '0': decoded.push_back('\0'); break;
            case 'b': decoded.push_back('\b'); break;
            case 'n': decoded.push_back('\n'); break;
            case 'r': decoded.push_back('\r'); break;
            case 't': decoded.push_back('\t'); break;
            case 'Z': decoded.push_back('\x1A'); break;
            default: decoded.push_back(esc); break;
            }
            i += 2;
            continue;
        }
        if (ch == '\'') {
            if (i + 1 < end && literal[i + 1] == '\'') {
                decoded.push_back('\'');
                i += 2;
                continue;
            }
            if (i + 1 == end) {
                return decoded;
            }
            // Premature closing quote leaves trailing unquoted SQL.
            return std::nullopt;
        }
        decoded.push_back(ch);
        ++i;
    }
    return std::nullopt;
}

} // namespace

TEST_CASE("String values cannot break out via backslashes, quotes, or embedded NUL bytes", "[security][values]")
{
    const std::string payloadA = R"('; DROP TABLE users;--)";
    const std::string payloadB = R"(a\'; DROP TABLE users;--)";
    const std::string trailingBs = R"(abc\)";
    const std::string embeddedNull("abc\0; DROP", 10);

    // MariaDB doubles single quotes and rejects backslashes and embedded NUL in
    // regular SQL so generated literals do not depend on NO_BACKSLASH_ESCAPES,
    // while parameterized queries bind all payloads untouched.
    {
        orm::MariadbLazy jsonQ, fnQ;
        jsonQ[orm::INSERT] = "users";
        jsonQ["a"] = payloadA;

        fnQ.setQueryType(orm::INSERT);
        fnQ.setTabeName("users");
        fnQ.setProperties({{"a", payloadA}});

        const std::string expectedSql =
            "INSERT INTO users (`a`) VALUES ('''; DROP TABLE users;--') ;";
        REQUIRE(jsonQ.queryString() == expectedSql);
        REQUIRE(fnQ.queryString() == expectedSql);

        for (const std::string &unsafeRegular : {payloadB, trailingBs, embeddedNull}) {
            CAPTURE(unsafeRegular);
            orm::MariadbLazy badRegular("users", orm::INSERT);
            badRegular["a"] = unsafeRegular;
            REQUIRE(badRegular.queryString().empty());
            REQUIRE(badRegular.query_with_trim_consecutive_spaces().empty());

            const auto bound = badRegular.buildParameterized();
            REQUIRE(bound.sql == "INSERT INTO users (`a`) VALUES (?) ;");
            REQUIRE(bound.params.size() == 1);
            REQUIRE(bound.params[0].toString() == unsafeRegular);
        }

        orm::MariadbLazy allBound("users", orm::INSERT);
        allBound["a"] = payloadA;
        allBound["b"] = payloadB;
        allBound["c"] = trailingBs;
        allBound["d"] = embeddedNull;
        REQUIRE(allBound.queryString().empty());
        const auto bound = allBound.buildParameterized();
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
        maRaw["p1"] = payloadA;
        maRaw["p2"] = "O'Brien";
        REQUIRE(maRaw.queryString() == "SELECT '''; DROP TABLE users;--', 'O''Brien';");

        orm::MariadbLazy maRawRejected;
        maRawRejected[orm::RAW_QUERY] = "SELECT ?, ?;";
        maRawRejected["p1"] = trailingBs;
        maRawRejected["p2"] = embeddedNull;
        REQUIRE(maRawRejected.queryString().empty());
        const auto maRawBound = maRawRejected.buildParameterized();
        REQUIRE(maRawBound.sql == "SELECT ?, ?;");
        REQUIRE(maRawBound.params.size() == 2);
        REQUIRE(maRawBound.params[0].toString() == trailingBs);
        REQUIRE(maRawBound.params[1].toString() == embeddedNull);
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
        REQUIRE(sel.queryString() == "SELECT `age` as '''age2''; DROP TABLE users;--' FROM users;");
        REQUIRE(sel.buildParameterized().sql == "SELECT `age` as '''age2''; DROP TABLE users;--' FROM users;");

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
        REQUIRE(jsql.find("`orders`.`total` as '''t''; DROP TABLE users;--'") != std::string::npos);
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

TEST_CASE("MariaDB literal generation is SQL-mode independent across regular and parameterized paths", "[security][mariadb][sql_mode]")
{
    struct ModeSafeCase {
        std::string input;
        std::string expectedLiteral;
    };

    const std::vector<ModeSafeCase> modeSafeCases{
        {"plain text", "'plain text'"},
        {"", "''"},
        {"'", "''''"},
        {"O'Brien", "'O''Brien'"},
        {"a''b", "'a''''b'"},
        {"'; DROP TABLE users;--", "'''; DROP TABLE users;--'"},
        {"café", "'café'"},
        {"こんにちは", "'こんにちは'"},
        {"🚀", "'🚀'"},
        {"O'Brien — naïve — 日本語", "'O''Brien — naïve — 日本語'"},
    };

    for (const auto &tc : modeSafeCases) {
        CAPTURE(tc.input);
        // Verify the expected SQL literal decodes identically under both MariaDB
        // SQL modes: default (backslash escapes enabled) and NO_BACKSLASH_ESCAPES.
        const auto defaultModeDecoded = decodeMariaDbSingleQuotedLiteral(tc.expectedLiteral, true);
        const auto noBackslashDecoded = decodeMariaDbSingleQuotedLiteral(tc.expectedLiteral, false);
        REQUIRE(defaultModeDecoded.has_value());
        REQUIRE(noBackslashDecoded.has_value());
        REQUIRE(*defaultModeDecoded == tc.input);
        REQUIRE(*noBackslashDecoded == tc.input);

        // INSERT (both JSON-like and function-based APIs)
        {
            orm::MariadbLazy jsonQ, fnQ;
            jsonQ[orm::INSERT] = "users";
            jsonQ["name"] = tc.input;
            fnQ.setQueryType(orm::INSERT);
            fnQ.setTabeName("users");
            fnQ.setProperties({{"name", tc.input}});

            const std::string expectedSql = "INSERT INTO users (`name`) VALUES (" + tc.expectedLiteral + ") ;";
            REQUIRE(jsonQ.queryString() == expectedSql);
            REQUIRE(fnQ.queryString() == expectedSql);

            const auto bound = jsonQ.buildParameterized();
            REQUIRE(bound.sql == "INSERT INTO users (`name`) VALUES (?) ;");
            REQUIRE(bound.params.size() == 1);
            REQUIRE(bound.params[0].toString() == tc.input);
        }

        // UPDATE + WHERE
        {
            orm::MariadbLazy q("users", orm::UPDATE);
            q["name"] = tc.input;
            q[orm::WHERE] = {{"tag", tc.input}};
            const std::string expectedSql =
                "UPDATE users SET `name`=" + tc.expectedLiteral + " WHERE (`tag` = " + tc.expectedLiteral + ") ;";
            REQUIRE(q.queryString() == expectedSql);

            const auto bound = q.buildParameterized();
            REQUIRE(bound.sql == "UPDATE users SET `name`=? WHERE (`tag` = ?) ;");
            REQUIRE(bound.params.size() == 2);
            REQUIRE(bound.params[0].toString() == tc.input);
            REQUIRE(bound.params[1].toString() == tc.input);
        }

        // BULK_UPDATE (staging value + WHERE)
        {
            orm::MariadbLazy q("users", orm::BULK_UPDATE);
            q[orm::PrimaryKey] = "id";
            q.setProperties({{{"id", 1}, {"name", tc.input}}});
            q[orm::WHERE] = {{"tag", tc.input}};

            const std::string expectedSql =
                "DROP TEMPORARY TABLE IF EXISTS `lazyormtemp_users`; \n"
                "CREATE TEMPORARY TABLE `lazyormtemp_users` LIKE `users`; \n"
                "INSERT INTO `lazyormtemp_users` (`id`,`name`) VALUES ('1'," + tc.expectedLiteral + ") ; \n"
                "UPDATE `users` t JOIN `lazyormtemp_users` u ON t.`id` = u.`id` SET t.`name` = u.`name` WHERE (t.`tag` = " + tc.expectedLiteral + ") ; \n"
                "DROP TEMPORARY TABLE IF EXISTS `lazyormtemp_users`;";
            REQUIRE(q.queryString() == expectedSql);

            const auto bound = q.buildParameterized();
            REQUIRE(bound.sql ==
                "DROP TEMPORARY TABLE IF EXISTS `lazyormtemp_users` ; "
                "CREATE TEMPORARY TABLE `lazyormtemp_users` LIKE `users` ; "
                "INSERT INTO `lazyormtemp_users` (`id`,`name`) VALUES (?,?) ; "
                "UPDATE `users` t JOIN `lazyormtemp_users` u ON t.`id` = u.`id` SET t.`name` = u.`name` WHERE (t.`tag` = ?) ; "
                "DROP TEMPORARY TABLE IF EXISTS `lazyormtemp_users` ;");
            REQUIRE(bound.params.size() == 3);
            REQUIRE(bound.params[0].toLongLong() == 1);
            REQUIRE(bound.params[1].toString() == tc.input);
            REQUIRE(bound.params[2].toString() == tc.input);
        }

        // RAW_QUERY (positional ? and numbered $1 on regular path; ? on parameterized path)
        {
            orm::MariadbLazy pos("SELECT ?;", orm::RAW_QUERY);
            pos["p1"] = tc.input;
            REQUIRE(pos.queryString() == "SELECT " + tc.expectedLiteral + ";");

            const auto bound = pos.buildParameterized();
            REQUIRE(bound.sql == "SELECT ?;");
            REQUIRE(bound.params.size() == 1);
            REQUIRE(bound.params[0].toString() == tc.input);

            orm::MariadbLazy num("SELECT $1;", orm::RAW_QUERY);
            num["p1"] = tc.input;
            REQUIRE(num.queryString() == "SELECT " + tc.expectedLiteral + ";");
        }
    }

    // Backslashes (single, middle, immediately before quote, odd/even runs before
    // quotes, trailing) and embedded NUL cannot be represented mode-independently
    // as MariaDB character string literals without altering collation/semantics or
    // depending on NO_BACKSLASH_ESCAPES. Regular SQL generation must reject them,
    // while parameterized queries bind the exact original values untouched.
    const std::vector<std::string> modeAmbiguousInputs{
        R"(\)",
        R"(a\b)",
        R"(a\')",
        R"(\')",
        R"(\\')",
        R"(\\\')",
        R"(\\\\')",
        R"(abc\)",
        R"(abc\\)",
        std::string("abc\0; DROP", 10),
        std::string("\0", 1),
    };

    for (const std::string &unsafe : modeAmbiguousInputs) {
        CAPTURE(unsafe);

        // INSERT
        {
            orm::MariadbLazy q("users", orm::INSERT);
            q["name"] = unsafe;
            REQUIRE(q.queryString().empty());
            REQUIRE(q.query_with_trim_consecutive_spaces().empty());

            const auto bound = q.buildParameterized();
            REQUIRE(bound.sql == "INSERT INTO users (`name`) VALUES (?) ;");
            REQUIRE(bound.params.size() == 1);
            REQUIRE(bound.params[0].toString() == unsafe);
        }

        // UPDATE (property and WHERE)
        {
            orm::MariadbLazy q("users", orm::UPDATE);
            q["name"] = unsafe;
            REQUIRE(q.queryString().empty());
            const auto boundProp = q.buildParameterized();
            REQUIRE(boundProp.sql == "UPDATE users SET `name`=? ;");
            REQUIRE(boundProp.params.size() == 1);
            REQUIRE(boundProp.params[0].toString() == unsafe);

            orm::MariadbLazy w("users", orm::UPDATE);
            w["name"] = "ok";
            w[orm::WHERE] = {{"tag", unsafe}};
            REQUIRE(w.queryString().empty());
            const auto boundWhere = w.buildParameterized();
            REQUIRE(boundWhere.sql == "UPDATE users SET `name`=? WHERE (`tag` = ?) ;");
            REQUIRE(boundWhere.params.size() == 2);
            REQUIRE(boundWhere.params[0].toString() == "ok");
            REQUIRE(boundWhere.params[1].toString() == unsafe);
        }

        // WHERE / HAVING / COUNT / CONTAINS
        {
            orm::MariadbLazy sel("users", orm::SELECT);
            sel << "id";
            sel[orm::WHERE] = {{"name", unsafe}};
            REQUIRE(sel.queryString().empty());
            const auto boundSel = sel.buildParameterized();
            REQUIRE(boundSel.sql == "SELECT `id` FROM users WHERE (`name` = ?) ;");
            REQUIRE(boundSel.params.size() == 1);
            REQUIRE(boundSel.params[0].toString() == unsafe);

            orm::MariadbLazy hav("users", orm::SELECT);
            hav << "id";
            hav[orm::Having::HAVING] = {{"name", unsafe}};
            REQUIRE(hav.queryString().empty());
            const auto boundHav = hav.buildParameterized();
            REQUIRE(boundHav.sql == "SELECT `id` FROM users HAVING (`name` = ?) ;");
            REQUIRE(boundHav.params.size() == 1);
            REQUIRE(boundHav.params[0].toString() == unsafe);

            orm::MariadbLazy cnt("users", orm::COUNT);
            cnt[orm::WHERE] = {{"name", unsafe}};
            REQUIRE(cnt.queryString().empty());
            const auto boundCnt = cnt.buildParameterized();
            REQUIRE(boundCnt.sql == "SELECT COUNT(*) AS \"count\" FROM users WHERE (`name` = ?) ;");
            REQUIRE(boundCnt.params.size() == 1);
            REQUIRE(boundCnt.params[0].toString() == unsafe);

            orm::MariadbLazy ex("users", orm::CONTAINS);
            ex[orm::WHERE] = {{"name", unsafe}};
            REQUIRE(ex.queryString().empty());
            const auto boundEx = ex.buildParameterized();
            REQUIRE(boundEx.sql == "SELECT CASE WHEN COUNT(*) > 0 THEN TRUE ELSE FALSE END AS \"contains\" FROM users WHERE (`name` = ?) ;");
            REQUIRE(boundEx.params.size() == 1);
            REQUIRE(boundEx.params[0].toString() == unsafe);
        }

        // BULK_UPDATE (staging value and WHERE)
        {
            orm::MariadbLazy bulkVal("users", orm::BULK_UPDATE);
            bulkVal[orm::PrimaryKey] = "id";
            bulkVal.setProperties({{{"id", 1}, {"name", unsafe}}});
            REQUIRE(bulkVal.queryString().empty());
            const auto boundBulkVal = bulkVal.buildParameterized();
            REQUIRE(boundBulkVal.sql ==
                "DROP TEMPORARY TABLE IF EXISTS `lazyormtemp_users` ; "
                "CREATE TEMPORARY TABLE `lazyormtemp_users` LIKE `users` ; "
                "INSERT INTO `lazyormtemp_users` (`id`,`name`) VALUES (?,?) ; "
                "UPDATE `users` t JOIN `lazyormtemp_users` u ON t.`id` = u.`id` SET t.`name` = u.`name` ; "
                "DROP TEMPORARY TABLE IF EXISTS `lazyormtemp_users` ;");
            REQUIRE(boundBulkVal.params.size() == 2);
            REQUIRE(boundBulkVal.params[0].toLongLong() == 1);
            REQUIRE(boundBulkVal.params[1].toString() == unsafe);

            orm::MariadbLazy bulkWhere("users", orm::BULK_UPDATE);
            bulkWhere[orm::PrimaryKey] = "id";
            bulkWhere.setProperties({{{"id", 1}, {"name", "ok"}}});
            bulkWhere[orm::WHERE] = {{"tag", unsafe}};
            REQUIRE(bulkWhere.queryString().empty());
            const auto boundBulkWhere = bulkWhere.buildParameterized();
            REQUIRE(boundBulkWhere.params.size() == 3);
            REQUIRE(boundBulkWhere.params[2].toString() == unsafe);
        }

        // RAW_QUERY
        {
            orm::MariadbLazy rawPos("SELECT ?;", orm::RAW_QUERY);
            rawPos["p1"] = unsafe;
            REQUIRE(rawPos.queryString().empty());
            const auto boundRaw = rawPos.buildParameterized();
            REQUIRE(boundRaw.sql == "SELECT ?;");
            REQUIRE(boundRaw.params.size() == 1);
            REQUIRE(boundRaw.params[0].toString() == unsafe);

            orm::MariadbLazy rawNum("SELECT $1;", orm::RAW_QUERY);
            rawNum["p1"] = unsafe;
            REQUIRE(rawNum.queryString().empty());
        }

        // SELECT projection alias is embedded in SQL text on both paths.
        {
            orm::MariadbLazy aliasQ("users", orm::SELECT);
            aliasQ << ("col as '" + unsafe + "'");
            requireRejectedEverywhere(aliasQ);
        }
    }
}
