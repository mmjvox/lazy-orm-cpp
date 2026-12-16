#include "RawQueryHelper.h"
#include <catch2/catch_all.hpp>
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
