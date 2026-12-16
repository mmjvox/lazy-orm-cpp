#include "DbList.h"
#include "LazyOrm.h"
#include "MariadbLazy.h"
#include "PostgreLazy.h"
#include "RawQueryHelper.h"
#include "SqliteLazy.h"
#include <catch2/catch_all.hpp>
#include <cstddef>
#include <limits>
#include <map>
#include <set>
#include <string>
#include <vector>

namespace orm = LazyOrm;
namespace raw = LazyOrm::RawQuery;
using Value = orm::DbVariant;

TEST_CASE("RawQuery::scan extracts exact token positions, lengths, and indices per dialect",
          "[regression][raw_query_helper]")
{
    // PostgreSQL numbered placeholders ignore literals, E-strings, dollar-quotes, and nested comments.
    {
        const std::string sql =
            R"(SELECT '$1', E'O\'$2', $$ $3 $$, /* outer /* $4 */ */ data ? 'k', $2, $10;)";
        const auto res = raw::scan(sql, raw::Dialect::PostgreSQL);
        REQUIRE(res.valid);
        REQUIRE(res.tokens.size() == 2);
        REQUIRE(res.tokens[0].numbered);
        REQUIRE(res.tokens[0].index == 2);
        REQUIRE(sql.substr(res.tokens[0].position, res.tokens[0].length) == "$2");
        REQUIRE(res.tokens[1].numbered);
        REQUIRE(res.tokens[1].index == 10);
        REQUIRE(sql.substr(res.tokens[1].position, res.tokens[1].length) == "$10");
    }

    // MariaDB positional and numbered modes, backslash-escaped quotes, '#' and '-- ' comments.
    {
        const std::string posSql = R"(SELECT '?', "?", `?`, 1--2, ? # ?)" "\n, /* ? */ ?;";
        const auto pos = raw::scan(posSql, raw::Dialect::MariaDB);
        REQUIRE(pos.valid);
        REQUIRE(pos.tokens.size() == 2);
        REQUIRE_FALSE(pos.tokens[0].numbered);
        REQUIRE(pos.tokens[0].index == 0);
        REQUIRE(pos.tokens[0].length == 1);
        REQUIRE(posSql.substr(pos.tokens[0].position, pos.tokens[0].length) == "?");
        REQUIRE(posSql.substr(pos.tokens[1].position, pos.tokens[1].length) == "?");

        const std::string numSql = "SELECT $2, $1;";
        const auto num = raw::scan(numSql, raw::Dialect::MariaDB);
        REQUIRE(num.valid);
        REQUIRE(num.tokens.size() == 2);
        REQUIRE(num.tokens[0].numbered);
        REQUIRE(num.tokens[0].index == 2);
        REQUIRE(num.tokens[1].numbered);
        REQUIRE(num.tokens[1].index == 1);
    }

    // SQLite bracket identifiers, '--' without whitespace, '#' non-comment, and EOF block comments.
    {
        const std::string sql = "SELECT [col?], ?, ?--?\n, # ?\n /* open comment ?";
        const auto res = raw::scan(sql, raw::Dialect::SQLite);
        REQUIRE(res.valid);
        REQUIRE(res.tokens.size() == 3);
        for (const auto &tok : res.tokens) {
            REQUIRE_FALSE(tok.numbered);
            REQUIRE(sql.substr(tok.position, tok.length) == "?");
        }
    }

    // Invalid inputs and malformed tokens across dialects.
    REQUIRE_FALSE(raw::scan("SELECT 1", static_cast<raw::Dialect>(99)).valid);
    REQUIRE_FALSE(raw::scan("", raw::Dialect::PostgreSQL).valid);
    REQUIRE_FALSE(raw::scan("   \t\r\n  ", raw::Dialect::MariaDB).valid);
    REQUIRE_FALSE(raw::scan(std::string("SELECT 1\0;", 10), raw::Dialect::SQLite).valid);
    REQUIRE_FALSE(raw::scan("SELECT ?1;", raw::Dialect::SQLite).valid);
    REQUIRE_FALSE(raw::scan("SELECT [unclosed;", raw::Dialect::SQLite).valid);
    REQUIRE_FALSE(raw::scan("SELECT 1 /* unclosed", raw::Dialect::MariaDB).valid);
    REQUIRE_FALSE(raw::scan("SELECT 1 /* /* nested */", raw::Dialect::PostgreSQL).valid);
    REQUIRE_FALSE(raw::scan("SELECT $0;", raw::Dialect::PostgreSQL).valid);
    REQUIRE_FALSE(raw::scan("SELECT $1abc;", raw::Dialect::PostgreSQL).valid);
    REQUIRE_FALSE(raw::scan("SELECT $;", raw::Dialect::PostgreSQL).valid);
    REQUIRE_FALSE(raw::scan("SELECT $99999999999999999999999999;", raw::Dialect::PostgreSQL).valid);
}

TEST_CASE("RawQuery::resolveParameters, contract validators, and renderParameter enforce documented semantics",
          "[regression][raw_query_helper]")
{
    // resolveParameters preserves std::map key ordering and tracks shorthand provenance.
    {
        const std::map<Value, Value> props{{"a", ""}, {"b", "b"}, {"c", "*"}};
        const std::set<Value> shorthand{"b"};
        const auto resolved = raw::resolveParameters(props, shorthand);
        REQUIRE(resolved.size() == 3);
        REQUIRE_FALSE(resolved[0].fromShorthand);
        REQUIRE(resolved[0].value.toString() == "");
        REQUIRE(resolved[1].fromShorthand);
        REQUIRE(resolved[1].value.toString() == "b");
        REQUIRE_FALSE(resolved[2].fromShorthand);
        REQUIRE(resolved[2].value.toString() == "*");

        REQUIRE(raw::renderParameter(resolved[0]) == "''");
        REQUIRE(raw::renderParameter(resolved[1]) == "'b'");
        REQUIRE(raw::renderParameter(resolved[2]) == "'*'");
        REQUIRE(raw::renderParameter(raw::ResolvedParameter{Value("*"), true}) == "*");
        // renderParameter() currently delegates non-wildcard values to DbVariant::setQuote().
        REQUIRE(raw::renderParameter(raw::ResolvedParameter{Value("O'Brien"), false}) ==
                Value("O'Brien").setQuote());
    }

    // numberedContractSatisfied boundary cases.
    {
        const auto noTokens = raw::scan("SELECT 1;", raw::Dialect::PostgreSQL);
        REQUIRE(raw::numberedContractSatisfied(noTokens, 0));
        REQUIRE_FALSE(raw::numberedContractSatisfied(noTokens, 1));

        const auto repeated = raw::scan("SELECT $2, $1, $2;", raw::Dialect::PostgreSQL);
        REQUIRE(raw::numberedContractSatisfied(repeated, 2));
        REQUIRE_FALSE(raw::numberedContractSatisfied(repeated, 1));
        REQUIRE_FALSE(raw::numberedContractSatisfied(repeated, 3));
        REQUIRE_FALSE(raw::numberedContractSatisfied(repeated, std::numeric_limits<size_t>::max()));

        const auto positional = raw::scan("SELECT ?;", raw::Dialect::MariaDB);
        REQUIRE_FALSE(raw::numberedContractSatisfied(positional, 1));

        const auto invalid = raw::scan("SELECT $0;", raw::Dialect::PostgreSQL);
        REQUIRE_FALSE(raw::numberedContractSatisfied(invalid, 0));
    }

    // positionalContractSatisfied boundary cases.
    {
        const auto noTokens = raw::scan("SELECT 1;", raw::Dialect::MariaDB);
        REQUIRE(raw::positionalContractSatisfied(noTokens, 0));
        REQUIRE_FALSE(raw::positionalContractSatisfied(noTokens, 1));

        const auto two = raw::scan("SELECT ?, ?;", raw::Dialect::SQLite);
        REQUIRE(raw::positionalContractSatisfied(two, 2));
        REQUIRE_FALSE(raw::positionalContractSatisfied(two, 1));
        REQUIRE_FALSE(raw::positionalContractSatisfied(two, 3));

        const auto numbered = raw::scan("SELECT $1;", raw::Dialect::MariaDB);
        REQUIRE_FALSE(raw::positionalContractSatisfied(numbered, 1));

        const auto invalid = raw::scan("SELECT 'unterminated", raw::Dialect::SQLite);
        REQUIRE_FALSE(raw::positionalContractSatisfied(invalid, 0));
    }
}

TEST_CASE("RawQuery::renderParameter preserves legacy DbVariant::setQuote contract in contrast to RAW_QUERY queryString",
          "[phase10_3][raw_query_helper][quoting]")
{
    const orm::BlobType cleanBlob{orm::ByteType{'a'}, orm::ByteType{'\''}, orm::ByteType{'b'}};
    const orm::BlobType bsBlob{orm::ByteType{'a'}, orm::ByteType{'\\'}, orm::ByteType{'b'}};

    // renderParameter() takes no Dialect and delegates non-wildcard values to DbVariant::setQuote().
    REQUIRE(raw::renderParameter({Value("O'Brien"), false}) == R"('O\'Brien')");
    REQUIRE(raw::renderParameter({Value(R"(a\b)"), false}) == R"('a\b')");
    REQUIRE(raw::renderParameter({Value(""), false}) == "''");
    REQUIRE(raw::renderParameter({Value(std::monostate{}), false}) == "NULL");
    REQUIRE(raw::renderParameter({Value("null"), false}) == "NULL");
    REQUIRE(raw::renderParameter({Value("true"), false}) == "true");
    REQUIRE(raw::renderParameter({Value("false"), false}) == "false");
    REQUIRE(raw::renderParameter({Value("[no']NOW()"), false}) == "NOW()");
    REQUIRE(raw::renderParameter({Value("[no`]1+1"), false}) == "1+1");
    REQUIRE(raw::renderParameter({Value(cleanBlob), false}) == R"('a\'b')");
    REQUIRE(raw::renderParameter({Value(bsBlob), false}) == R"('a\b')");
    REQUIRE(raw::renderParameter({Value("*"), true}) == "*");
    REQUIRE(raw::renderParameter({Value("*"), false}) == "'*'");

    // RAW_QUERY queryString() routes through SqlComposition::quoteValue() instead,
    // using '' quote doubling on all dialects and rejecting '\' and '\0' on MariaDB.
    orm::PostgreLazy pg("SELECT $1, $2;", orm::RAW_QUERY);
    pg["a"] = "O'Brien";
    pg["b"] = bsBlob;
    REQUIRE(pg.queryString() == R"(SELECT 'O''Brien', 'a\b';)");

    orm::SqliteLazy sq("SELECT ?, ?;", orm::RAW_QUERY);
    sq["a"] = "O'Brien";
    sq["b"] = bsBlob;
    REQUIRE(sq.queryString() == R"(SELECT 'O''Brien', 'a\b';)");

    orm::MariadbLazy ma("SELECT ?;", orm::RAW_QUERY);
    ma["a"] = "O'Brien";
    REQUIRE(ma.queryString() == "SELECT 'O''Brien';");
    ma["a"] = R"(a\b)";
    REQUIRE(ma.queryString().empty());
    ma["a"] = std::string("a\0b", 3);
    REQUIRE(ma.queryString().empty());

    // buildParameterized() binds raw markers and binary payloads untouched.
    orm::MariadbLazy maBound("SELECT ?, ?;", orm::RAW_QUERY);
    maBound["a"] = "[no']CURRENT_TIMESTAMP";
    maBound["b"] = std::string("a\0b", 3);
    const auto bound = maBound.buildParameterized();
    REQUIRE(bound.sql == "SELECT ?, ?;");
    REQUIRE(bound.params.size() == 2);
    REQUIRE(bound.params[0].toString() == "[no']CURRENT_TIMESTAMP");
    REQUIRE(bound.params[1].toString() == std::string("a\0b", 3));
}

TEST_CASE("RAW_QUERY rejects DbList values consistently across regular and parameterized paths",
          "[phase10_3][raw_query][dblist]")
{
    const orm::DbList nonEmpty{1, 2};
    const orm::DbList emptyList{};
    const orm::DbList nested{1, orm::DbList{2, 3}};

    for (const auto &listVal : {nonEmpty, emptyList, nested}) {
        // Positional '?' on MariaDB and SQLite, and numbered '$1' on PostgreSQL.
        for (const auto dbms : {orm::LazyOrm::MariaDB, orm::LazyOrm::Postgres, orm::LazyOrm::Sqlite3}) {
            const std::string sql = dbms == orm::LazyOrm::Postgres ? "SELECT $1;" : "SELECT ?;";
            orm::LazyOrm q;
            q[orm::RAW_QUERY] = sql;
            q["ids"] = listVal;
            REQUIRE(q.queryString(dbms).empty());
            const auto bound = q.buildParameterized(dbms);
            REQUIRE(bound.sql.empty());
            REQUIRE(bound.params.empty());
        }

        // Numbered '$1' on MariaDB/SQLite regular path and repeated '$1, $1' on PostgreSQL.
        {
            orm::MariadbLazy ma("SELECT $1;", orm::RAW_QUERY);
            ma["ids"] = listVal;
            REQUIRE(ma.queryString().empty());
            REQUIRE(ma.buildParameterized().sql.empty());

            orm::SqliteLazy sq("SELECT $1;", orm::RAW_QUERY);
            sq["ids"] = listVal;
            REQUIRE(sq.queryString().empty());
            REQUIRE(sq.buildParameterized().sql.empty());

            orm::PostgreLazy pg("SELECT $1, $1;", orm::RAW_QUERY);
            pg["ids"] = listVal;
            REQUIRE(pg.queryString().empty());
            REQUIRE(pg.buildParameterized().sql.empty());
        }

        // Mixed valid scalar + DbList parameter must also fail closed without partial params.
        {
            orm::PostgreLazy pg("SELECT $1, $2;", orm::RAW_QUERY);
            pg["a"] = "ok";
            pg["b"] = listVal;
            REQUIRE(pg.queryString().empty());
            const auto bound = pg.buildParameterized();
            REQUIRE(bound.sql.empty());
            REQUIRE(bound.params.empty());
        }
    }
}

TEST_CASE("RawQuery scanner and renderer handle UTF-8 identifiers, escaped quotes, comments, and repeated placeholders",
          "[phase10_3][raw_query][scanner]")
{
    // Non-ASCII identifier characters keep $1 attached as part of the identifier.
    {
        const std::string sql = "SELECT café$1, $1;";
        const auto res = raw::scan(sql, raw::Dialect::PostgreSQL);
        REQUIRE(res.valid);
        REQUIRE(res.tokens.size() == 1);
        REQUIRE(res.tokens[0].index == 1);
        REQUIRE(sql.substr(res.tokens[0].position, res.tokens[0].length) == "$1");

        orm::PostgreLazy pg(sql, orm::RAW_QUERY);
        pg["p"] = 7;
        REQUIRE(pg.queryString() == "SELECT café$1, '7';");
        REQUIRE(pg.buildParameterized().params.size() == 1);
    }

    // Escaped trailing backslashes close E'...' (PostgreSQL) and '...' (MariaDB) so $1 / ? remain placeholders.
    {
        orm::PostgreLazy pg(R"(SELECT E'a\\'$1;)", orm::RAW_QUERY);
        pg["p"] = 9;
        REQUIRE(pg.queryString() == R"(SELECT E'a\\''9';)");
        REQUIRE(pg.buildParameterized().params.size() == 1);

        orm::MariadbLazy ma(R"(SELECT 'a\\'?)", orm::RAW_QUERY);
        ma["p"] = 9;
        REQUIRE(ma.queryString() == R"(SELECT 'a\\''9')");
        REQUIRE(ma.buildParameterized().params.size() == 1);
    }

    // MariaDB '--' at EOF or followed by tab is a comment; SQLite unclosed /* hides '?'.
    {
        const auto maEof = raw::scan("SELECT ? --", raw::Dialect::MariaDB);
        REQUIRE(maEof.valid);
        REQUIRE(maEof.tokens.size() == 1);

        orm::SqliteLazy sq("SELECT ? /* hidden ?", orm::RAW_QUERY);
        sq["p"] = "ok";
        REQUIRE(sq.queryString() == "SELECT 'ok' /* hidden ?");
        REQUIRE(sq.buildParameterized().params.size() == 1);
    }

    // MariaDB and SQLite accept numbered $N on regular path (including repeated/out-of-order)
    // while rejecting numbered $N on buildParameterized().
    for (const auto dbms : {orm::LazyOrm::MariaDB, orm::LazyOrm::Sqlite3}) {
        orm::LazyOrm q;
        q[orm::RAW_QUERY] = "SELECT $2, $1, $2;";
        q["a"] = "first";
        q["b"] = "second";
        REQUIRE(q.queryString(dbms) == "SELECT 'second', 'first', 'second';");
        const auto bound = q.buildParameterized(dbms);
        REQUIRE(bound.sql.empty());
        REQUIRE(bound.params.empty());
    }
}
