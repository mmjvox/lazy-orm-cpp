#include "query_builder_checks.h"
#include "DbList.h"
#include "LazyOrm.h"
#include "MariadbLazy.h"
#include "PostgreLazy.h"
#include "SqliteLazy.h"
#include "WhereFilterPostgre.h"
#include <catch2/catch_all.hpp>
#include <cstddef>
#include <limits>
#include <stdexcept>
#include <string>
#include <vector>

namespace orm = LazyOrm;
using QueryBuilderChecks::dialectSql;
using QueryBuilderChecks::requireQuery;
using Value = orm::DbVariant;
using Batch = std::list<std::map<Value, Value>>;

namespace {

orm::BlobType makeBlob(const std::string &bytes)
{
    orm::BlobType blob;
    blob.reserve(bytes.size());
    for (unsigned char ch : bytes) {
        blob.push_back(static_cast<orm::ByteType>(ch));
    }
    return blob;
}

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

TEST_CASE("BlobType follows dialect literal escaping, rejection, and binary binding contracts",
          "[regression][blob][security]")
{
    const auto emptyBlob = makeBlob("");
    const auto quoteBlob = makeBlob("O'Brien");
    const auto backslashBlob = makeBlob(R"(a\b)");
    const auto nulBlob = makeBlob(std::string("a\0b", 3));

    // Clean and single-quoted blobs work across all three dialects in both paths.
    for (const auto dbms : {orm::LazyOrm::MariaDB, orm::LazyOrm::Postgres, orm::LazyOrm::Sqlite3}) {
        const bool pg = dbms == orm::LazyOrm::Postgres;
        orm::LazyOrm ins;
        ins[orm::INSERT] = "files";
        ins["a"] = emptyBlob;
        ins["b"] = quoteBlob;
        REQUIRE(ins.queryString(dbms) == dialectSql("INSERT INTO files (`a`,`b`) VALUES ('','O''Brien') ;", pg));
        const auto bound = ins.buildParameterized(dbms);
        REQUIRE(bound.sql == dialectSql("INSERT INTO files (`a`,`b`) VALUES (?,?) ;", pg, true));
        REQUIRE(bound.params.size() == 2);
        REQUIRE(bound.params[0].isBlob());
        REQUIRE(bound.params[0].toBlob() == emptyBlob);
        REQUIRE(bound.params[1].isBlob());
        REQUIRE(bound.params[1].toBlob() == quoteBlob);
    }

    // MariaDB rejects blobs containing backslash or NUL in regular SQL across all write/filter/raw paths,
    // while PostgreSQL and SQLite accept backslash blobs in regular SQL and reject NUL blobs in regular SQL.
    for (const auto &blob : {backslashBlob, nulBlob}) {
        // INSERT
        {
            orm::MariadbLazy ma("files", orm::INSERT);
            ma["payload"] = blob;
            REQUIRE(ma.queryString().empty());
            const auto maBound = ma.buildParameterized();
            REQUIRE(maBound.sql == "INSERT INTO files (`payload`) VALUES (?) ;");
            REQUIRE(maBound.params.size() == 1);
            REQUIRE(maBound.params[0].toBlob() == blob);

            for (const auto dbms : {orm::LazyOrm::Postgres, orm::LazyOrm::Sqlite3}) {
                const bool pg = dbms == orm::LazyOrm::Postgres;
                orm::LazyOrm q;
                q[orm::INSERT] = "files";
                q["payload"] = blob;
                if (blob == backslashBlob) {
                    REQUIRE(q.queryString(dbms) == dialectSql(R"(INSERT INTO files (`payload`) VALUES ('a\b') ;)", pg));
                } else {
                    REQUIRE(q.queryString(dbms).empty());
                }
                const auto bound = q.buildParameterized(dbms);
                REQUIRE(bound.sql == dialectSql("INSERT INTO files (`payload`) VALUES (?) ;", pg, true));
                REQUIRE(bound.params.size() == 1);
                REQUIRE(bound.params[0].toBlob() == blob);
            }
        }

        // BULK_INSERT
        {
            orm::MariadbLazy ma("files", orm::BULK_INSERT);
            ma.setProperties({{{"payload", blob}}});
            REQUIRE(ma.queryString().empty());
            REQUIRE(ma.buildParameterized().params.at(0).toBlob() == blob);

            orm::PostgreLazy pg("files", orm::BULK_INSERT);
            pg.setProperties({{{"payload", blob}}});
            if (blob == backslashBlob) {
                REQUIRE(pg.queryString() == R"(INSERT INTO files ("payload") VALUES ('a\b') ;)");
            } else {
                REQUIRE(pg.queryString().empty());
            }
            REQUIRE(pg.buildParameterized().params.at(0).toBlob() == blob);
        }

        // BULK_UPDATE
        {
            orm::MariadbLazy ma("files", orm::BULK_UPDATE);
            ma.setPrimaryKey("id");
            ma.setProperties({{{"id", 1}, {"payload", blob}}});
            REQUIRE(ma.queryString().empty());
            REQUIRE(ma.buildParameterized().params.at(0).toLongLong() == 1);
            REQUIRE(ma.buildParameterized().params.at(1).toBlob() == blob);

            orm::SqliteLazy sq("files", orm::BULK_UPDATE);
            sq.setPrimaryKey("id");
            sq.setProperties({{{"id", 1}, {"payload", blob}}});
            if (blob == backslashBlob) {
                REQUIRE(sq.queryString().find(R"(VALUES ('1','a\b'))") != std::string::npos);
            } else {
                REQUIRE(sq.queryString().empty());
            }
            REQUIRE(sq.buildParameterized().params.at(1).toBlob() == blob);
        }

        // WHERE & HAVING
        {
            orm::MariadbLazy ma("files", orm::SELECT);
            ma << "id";
            ma[orm::WHERE] = {{"payload", blob}};
            REQUIRE(ma.queryString().empty());
            REQUIRE(ma.buildParameterized().params.at(0).toBlob() == blob);

            orm::MariadbLazy maHav("files", orm::SELECT);
            maHav << "id";
            maHav[orm::Having::HAVING] = {{"payload", blob}};
            REQUIRE(maHav.queryString().empty());
            REQUIRE(maHav.buildParameterized().params.at(0).toBlob() == blob);
        }

        // RAW_QUERY
        {
            orm::MariadbLazy maRaw("SELECT ?;", orm::RAW_QUERY);
            maRaw["p"] = blob;
            REQUIRE(maRaw.queryString().empty());
            REQUIRE(maRaw.buildParameterized().params.at(0).toBlob() == blob);

            orm::PostgreLazy pgRaw("SELECT $1;", orm::RAW_QUERY);
            pgRaw["p"] = blob;
            if (blob == backslashBlob) {
                REQUIRE(pgRaw.queryString() == R"(SELECT 'a\b';)");
            } else {
                REQUIRE(pgRaw.queryString().empty());
            }
            REQUIRE(pgRaw.buildParameterized().params.at(0).toBlob() == blob);
        }
    }
}

TEST_CASE("Numeric boundaries and sentinel case sensitivity agree across dialects",
          "[regression][values][types]")
{
    const auto umax = std::numeric_limits<unsigned long long>::max();
    for (const auto dbms : {orm::LazyOrm::MariaDB, orm::LazyOrm::Postgres, orm::LazyOrm::Sqlite3}) {
        const bool pg = dbms == orm::LazyOrm::Postgres;
        orm::LazyOrm ins;
        ins[orm::INSERT] = "metrics";
        ins["a_neg"] = -42;
        ins["b_zero"] = 0;
        ins["c_uint"] = 77u;
        ins["d_umax"] = umax;
        ins["e_dbl"] = 3.5;
        ins["f_true_str"] = "True";
        ins["g_false_str"] = "FALSE";
        ins["h_null_str"] = "Null";

        const std::string expectedRegular = dialectSql(
            "INSERT INTO metrics (`a_neg`,`b_zero`,`c_uint`,`d_umax`,`e_dbl`,`f_true_str`,`g_false_str`,`h_null_str`) "
            "VALUES ('-42','0','77','" + std::to_string(umax) + "','3.5',True,FALSE,NULL) ;", pg);
        REQUIRE(ins.queryString(dbms) == expectedRegular);

        const auto bound = ins.buildParameterized(dbms);
        REQUIRE(bound.sql == dialectSql(
            "INSERT INTO metrics (`a_neg`,`b_zero`,`c_uint`,`d_umax`,`e_dbl`,`f_true_str`,`g_false_str`,`h_null_str`) "
            "VALUES (?,?,?,?,?,?,?,?) ;", pg, true));
        REQUIRE(bound.params.size() == 8);
        REQUIRE(bound.params[0].typeName() == "int");
        REQUIRE(bound.params[0].toLongLong() == -42);
        REQUIRE(bound.params[1].typeName() == "int");
        REQUIRE(bound.params[1].toLongLong() == 0);
        REQUIRE(bound.params[2].typeName() == "uint");
        REQUIRE(bound.params[2].toULongLong() == 77u);
        REQUIRE(bound.params[3].typeName() == "uint");
        REQUIRE(bound.params[3].toULongLong() == umax);
        REQUIRE(bound.params[4].typeName() == "float");
        REQUIRE(bound.params[4].toLongDouble() == 3.5L);
        REQUIRE(bound.params[5].typeName() == "boolean");
        REQUIRE(bound.params[5].toBool());
        REQUIRE(bound.params[6].typeName() == "boolean");
        REQUIRE_FALSE(bound.params[6].toBool());
        REQUIRE(bound.params[7].typeName().empty());
    }
}

TEST_CASE("DbList handles empty IN/NOT IN lists and is rejected everywhere else",
          "[regression][dblist][validation]")
{
    const orm::DbList list{1, 2};
    const orm::DbList emptyList{};
    const orm::DbList nestedList{1, orm::DbList{2, 3}};

    // Empty DbList in IN / NOT IN has no portable SQL rewrite:
    // - MariaDB and PostgreSQL forbid empty `IN ()` / `NOT IN ()` syntax, so both
    //   regular and parameterized paths reject empty lists on those dialects.
    // - SQLite explicitly allows empty `IN ()` / `NOT IN ()` expression lists.
    for (const std::string op : {"IN", "NOT IN"}) {
        CAPTURE(op);
        for (const bool useHaving : {false, true}) {
            orm::MariadbLazy ma("items", orm::SELECT);
            orm::PostgreLazy pg("items", orm::SELECT);
            orm::SqliteLazy sq("items", orm::SELECT);
            ma << "id"; pg << "id"; sq << "id";
            if (useHaving) {
                ma[orm::GROUPBY] = "id";
                pg[orm::GROUPBY] = "id";
                sq[orm::GROUPBY] = "id";
                ma[orm::Having::HAVING] = {{"id", op, emptyList}};
                pg[orm::Having::HAVING] = {{"id", op, emptyList}};
                sq[orm::Having::HAVING] = {{"id", op, emptyList}};
            } else {
                ma[orm::WHERE] = {{"id", op, emptyList}};
                pg[orm::WHERE] = {{"id", op, emptyList}};
                sq[orm::WHERE] = {{"id", op, emptyList}};
            }
            requireRejectedEverywhere(ma);
            requireRejectedEverywhere(pg);

            const std::string clause = useHaving ? " GROUP BY `id` HAVING " : " WHERE ";
            const std::string expectedSq = "SELECT `id` FROM items" + clause + "(`id` " + op + " ()) ;";
            requireQuery(sq, false, expectedSq, expectedSq, {});
        }
    }

    {
        orm::LazyOrm q;
        q[orm::SELECT] = "items";
        q << "id";
        q[orm::WHERE] = {{"id", "IN", emptyList}, {"AND"}, {"kind", "NOT IN", emptyList}};
        for (const auto dbms : {orm::LazyOrm::MariaDB, orm::LazyOrm::Postgres}) {
            REQUIRE(q.queryString(dbms).empty());
            REQUIRE(q.buildParameterized(dbms).sql.empty());
            REQUIRE(q.buildParameterized(dbms).params.empty());
        }
        REQUIRE(q.queryString(orm::LazyOrm::Sqlite3) ==
                "SELECT `id` FROM items WHERE ((`id` IN ()) AND (`kind` NOT IN ())) ;");
        const auto sqBound = q.buildParameterized(orm::LazyOrm::Sqlite3);
        REQUIRE(sqBound.sql ==
                "SELECT `id` FROM items WHERE ((`id` IN ()) AND (`kind` NOT IN ())) ;");
        REQUIRE(sqBound.params.empty());

        // Non-empty DbList remains supported identically across all three dialects.
        q[orm::WHERE].setWhereFilterVector({
            orm::WhereFilter{{"id", "IN", list}},
            orm::WhereFilter{"AND"},
            orm::WhereFilter{{"kind", "NOT IN", list}},
        });
        for (const auto dbms : {orm::LazyOrm::MariaDB, orm::LazyOrm::Postgres, orm::LazyOrm::Sqlite3}) {
            const bool pg = dbms == orm::LazyOrm::Postgres;
            REQUIRE(q.queryString(dbms) == dialectSql(
                "SELECT `id` FROM items WHERE (`id` IN (1,2)) AND (`kind` NOT IN (1,2)) ;", pg));
            const auto bound = q.buildParameterized(dbms);
            REQUIRE(bound.sql == dialectSql(
                "SELECT `id` FROM items WHERE (`id` IN (?,?)) AND (`kind` NOT IN (?,?)) ;", pg, true));
            REQUIRE(bound.params == std::vector<Value>{1, 2, 1, 2});
        }
    }

    // Nested DbList inside IN / NOT IN is rejected across all dialects.
    for (const std::string op : {"IN", "NOT IN"}) {
        orm::MariadbLazy ma("items", orm::SELECT);
        orm::PostgreLazy pg("items", orm::SELECT);
        orm::SqliteLazy sq("items", orm::SELECT);
        ma << "id"; pg << "id"; sq << "id";
        ma[orm::WHERE] = {{"id", op, nestedList}};
        pg[orm::WHERE] = {{"id", op, nestedList}};
        sq[orm::WHERE] = {{"id", op, nestedList}};
        requireRejectedEverywhere(ma);
        requireRejectedEverywhere(pg);
        requireRejectedEverywhere(sq);
    }

    // DbList is rejected in INSERT, UPDATE, INSERT_UPDATE, BULK_INSERT, BULK_UPDATE,
    // 2-arg WHERE, non-IN 3-arg WHERE, BETWEEN bounds, and 1-arg raw condition.
    for (const auto type : {orm::INSERT, orm::UPDATE, orm::INSERT_UPDATE}) {
        orm::MariadbLazy ma("items", type);
        orm::PostgreLazy pg("items", type);
        orm::SqliteLazy sq("items", type);
        if (type == orm::INSERT_UPDATE) {
            pg[orm::UniqueKeys] = {"id"};
            sq[orm::UniqueKeys] = {"id"};
            ma["id"] = 1; pg["id"] = 1; sq["id"] = 1;
            ma["[update]tags"] = list; pg["[update]tags"] = list; sq["[update]tags"] = list;
        } else {
            ma["tags"] = list; pg["tags"] = list; sq["tags"] = list;
        }
        requireRejectedEverywhere(ma);
        requireRejectedEverywhere(pg);
        requireRejectedEverywhere(sq);
    }

    {
        orm::PostgreLazy bulkIns("items", orm::BULK_INSERT);
        bulkIns.setProperties({{{"tags", list}}});
        requireRejectedEverywhere(bulkIns);

        orm::MariadbLazy bulkUpd("items", orm::BULK_UPDATE);
        bulkUpd.setPrimaryKey("id");
        bulkUpd.setProperties({{{"id", 1}, {"tags", list}}});
        requireRejectedEverywhere(bulkUpd);
    }

    for (const auto &badCond : std::vector<std::vector<Value>>{
             {list},
             {"id", list},
             {"id", "LIKE", list},
             {"id", "BETWEEN", list, "AND", 5},
             {"id", "NOT BETWEEN", 1, "AND", list},
         }) {
        orm::MariadbLazy ma("items", orm::SELECT);
        orm::PostgreLazy pg("items", orm::SELECT);
        orm::SqliteLazy sq("items", orm::SELECT);
        ma << "id"; pg << "id"; sq << "id";
        ma[orm::WHERE] = orm::WhereFilter(badCond);
        pg[orm::WHERE] = orm::WhereFilter(badCond);
        sq[orm::WHERE] = orm::WhereFilter(badCond);
        requireRejectedEverywhere(ma);
        requireRejectedEverywhere(pg);
        requireRejectedEverywhere(sq);
    }

    // RAW_QUERY regular path rejects DbList values.
    {
        orm::MariadbLazy raw("SELECT ?;", orm::RAW_QUERY);
        raw["p"] = list;
        REQUIRE(raw.queryString().empty());
    }
}

TEST_CASE("WHERE and HAVING validate full operator matrix, arities, column types, and projection edges",
          "[regression][where][having][validation]")
{
    const std::vector<std::string> validOps{
        "=", "!=", "<>", "<", "<=", ">", ">=", "<=>",
        "IS", "IS NOT", "LIKE", "NOT LIKE", "ILIKE", "NOT ILIKE",
        "SIMILAR TO", "NOT SIMILAR TO", "REGEXP", "NOT REGEXP",
        "RLIKE", "NOT RLIKE", "GLOB", "NOT GLOB", "MATCH", "NOT MATCH",
        "  not   like  "
    };
    const std::vector<std::string> expectedOps{
        "=", "!=", "<>", "<", "<=", ">", ">=", "<=>",
        "IS", "IS NOT", "LIKE", "NOT LIKE", "ILIKE", "NOT ILIKE",
        "SIMILAR TO", "NOT SIMILAR TO", "REGEXP", "NOT REGEXP",
        "RLIKE", "NOT RLIKE", "GLOB", "NOT GLOB", "MATCH", "NOT MATCH",
        "not like"
    };

    for (size_t i = 0; i < validOps.size(); ++i) {
        CAPTURE(validOps[i]);
        for (const auto dbms : {orm::LazyOrm::MariaDB, orm::LazyOrm::Postgres, orm::LazyOrm::Sqlite3}) {
            const bool pg = dbms == orm::LazyOrm::Postgres;
            orm::LazyOrm q;
            q[orm::SELECT] = "items";
            q << "id";
            q[orm::WHERE] = {{"col", validOps[i], "val"}};
            REQUIRE(q.queryString(dbms) == dialectSql(
                "SELECT `id` FROM items WHERE (`col` " + expectedOps[i] + " 'val') ;", pg));
            const auto bound = q.buildParameterized(dbms);
            REQUIRE(bound.sql == dialectSql(
                "SELECT `id` FROM items WHERE (`col` " + expectedOps[i] + " ?) ;", pg, true));
            REQUIRE(bound.params == std::vector<Value>{"val"});
        }
    }

    // Invalid arities (4 and 6), bad BETWEEN variants, and invalid column types.
    for (const auto &badCond : std::vector<std::vector<Value>>{
             {"a", "=", 1, 2},
             {"a", "BETWEEN", 1, "AND", 2, 3},
             {"a", "BETWEEN", 1, "OR", 2},
             {"a", "NOT BETWEEN", 1, "OR", 2},
             {"a", "IS", 1, "AND", 2},
             {std::monostate{}, 1},
             {true, 1},
             {makeBlob("x"), 1},
             {"   ", "=", 1},
             {std::string("a\0b", 3), "=", 1},
         }) {
        CAPTURE(badCond.size());
        for (const bool useHaving : {false, true}) {
            orm::MariadbLazy ma("items", orm::SELECT);
            orm::PostgreLazy pg("items", orm::SELECT);
            orm::SqliteLazy sq("items", orm::SELECT);
            ma << "id"; pg << "id"; sq << "id";
            if (useHaving) {
                ma[orm::Having::HAVING] = orm::HavingFilter(badCond);
                pg[orm::Having::HAVING] = orm::HavingFilter(badCond);
                sq[orm::Having::HAVING] = orm::HavingFilter(badCond);
            } else {
                ma[orm::WHERE] = orm::WhereFilter(badCond);
                pg[orm::WHERE] = orm::WhereFilter(badCond);
                sq[orm::WHERE] = orm::WhereFilter(badCond);
            }
            requireRejectedEverywhere(ma);
            requireRejectedEverywhere(pg);
            requireRejectedEverywhere(sq);
        }
    }

    // Invalid SELECT projections and COUNT_PROPS are rejected on both paths across all dialects.
    for (const std::string &badProj : {
             std::string(""),
             std::string("   "),
             std::string("[func]   "),
             std::string("[no']   "),
             std::string("[no`]   "),
             std::string("col\0bad", 7),
         }) {
        CAPTURE(badProj);
        orm::MariadbLazy ma("items", orm::SELECT);
        orm::PostgreLazy pg("items", orm::SELECT);
        orm::SqliteLazy sq("items", orm::SELECT);
        ma << badProj; pg << badProj; sq << badProj;
        requireRejectedEverywhere(ma);
        requireRejectedEverywhere(pg);
        requireRejectedEverywhere(sq);
    }

    // Trimming removes leading/trailing spaces, so " as alias" and "col as " are
    // quoted as ordinary column names rather than parsed as aliases.
    {
        orm::MariadbLazy ma("items", orm::SELECT);
        ma << " as alias" << "col as ";
        REQUIRE(ma.queryString() == "SELECT `as alias`,`col as` FROM items;");
    }

    for (const std::string &badCount : {
             std::string(""),
             std::string("   "),
             std::string("[DISTINCT]"),
             std::string("[DISTINCT]   "),
             std::string("[func]   "),
             std::string("a\0b", 3),
         }) {
        CAPTURE(badCount);
        orm::MariadbLazy ma("items", orm::SELECT);
        orm::PostgreLazy pg("items", orm::SELECT);
        orm::SqliteLazy sq("items", orm::SELECT);
        ma[orm::COUNT_PROPS] = {badCount};
        pg[orm::COUNT_PROPS] = {badCount};
        sq[orm::COUNT_PROPS] = {badCount};
        requireRejectedEverywhere(ma);
        requireRejectedEverywhere(pg);
        requireRejectedEverywhere(sq);
    }
}

TEST_CASE("WhereFilter explicit C-string constructors and WhereFilterPostgre standalone contracts",
          "[regression][where][filter]")
{
    char mutableRaw[] = "x = 1";
    orm::WhereFilter fromMutableChar(mutableRaw);
    REQUIRE(fromMutableChar.toString() == " WHERE x = 1 ");

    char *nullMutable = nullptr;
    REQUIRE_THROWS_AS(orm::WhereFilter(nullMutable), std::invalid_argument);
    REQUIRE_THROWS_AS(orm::HavingFilter(nullMutable), std::invalid_argument);

    orm::WhereFilterPostgre emptyPg;
    REQUIRE(emptyPg.empty());
    REQUIRE(emptyPg.toString().empty());

    orm::WhereFilterPostgre wfp(orm::WhereFilter{{"id", ">", 5}});
    REQUIRE(wfp.toString() == R"( WHERE ("id" > '5') )");
    wfp = orm::WhereFilterPostgre(orm::WhereFilter{{"active", true}});
    REQUIRE(wfp.toString() == R"( WHERE ("id" > '5') AND ("active" = true) )");
}

TEST_CASE("BULK_INSERT and BULK_UPDATE enforce batch validation, staging length limit, and key contracts",
          "[regression][bulk_insert][bulk_update][validation]")
{
    // BULK_INSERT rejects empty batches, empty rows, mismatched sizes, and unsafe keys.
    {
        for (const Batch &badBatch : std::vector<Batch>{
                 Batch{},
                 Batch{{}},
                 Batch{{{"id", 1}}, {{"id", 2}, {"name", "extra"}}},
             }) {
            orm::MariadbLazy ma("items", orm::BULK_INSERT);
            orm::PostgreLazy pg("items", orm::BULK_INSERT);
            orm::SqliteLazy sq("items", orm::BULK_INSERT);
            ma.setProperties(badBatch);
            pg.setProperties(badBatch);
            sq.setProperties(badBatch);
            requireRejectedEverywhere(ma);
            requireRejectedEverywhere(pg);
            requireRejectedEverywhere(sq);
        }

        // [no'] and [func] markers in BULK_INSERT column keys are quoted as literal identifiers.
        orm::MariadbLazy ma("items", orm::BULK_INSERT);
        ma.setProperties({{{"[func]x", 1}}, {{"[func]x", 2}}});
        requireQuery(ma, false,
                     "INSERT INTO items (`[func]x`) VALUES ('1'),('2') ;",
                     "INSERT INTO items (`[func]x`) VALUES (?),(?) ;",
                     {1, 2});
    }

    // BULK_UPDATE staging table name is capped at 63 chars deterministically across all 3 dialects.
    {
        const std::string longTable = "very_long_schema_name.very_long_table_name_exceeding_identifier_limit";
        for (const auto dbms : {orm::LazyOrm::MariaDB, orm::LazyOrm::Postgres, orm::LazyOrm::Sqlite3}) {
            orm::LazyOrm q;
            q[orm::BULK_UPDATE] = longTable;
            q.setPrimaryKey("id");
            q.setProperties({{{"id", 1}, {"val", "a"}}});
            const std::string sql = q.queryString(dbms);
            const auto bound = q.buildParameterized(dbms);
            REQUIRE_FALSE(sql.empty());
            REQUIRE_FALSE(bound.sql.empty());

            const auto pos = sql.find("lazyormtemp_");
            REQUIRE(pos != std::string::npos);
            const auto end = sql.find_first_of("`\"", pos);
            REQUIRE(end != std::string::npos);
            const std::string staging = sql.substr(pos, end - pos);
            REQUIRE(staging.size() == 63);
            REQUIRE(bound.sql.find(staging) != std::string::npos);
        }
    }

    // BULK_UPDATE schema-qualified table works on MariaDB as well as PostgreSQL and SQLite.
    {
        orm::MariadbLazy ma("app.users", orm::BULK_UPDATE);
        ma.setPrimaryKey("id");
        ma.setProperties({{{"id", 1}, {"name", "Lee"}}});
        ma[orm::WHERE] = {{"active", true}};
        const std::string sql = ma.queryString();
        REQUIRE(sql.find("CREATE TEMPORARY TABLE `lazyormtemp_app_users` LIKE `app`.`users`;") != std::string::npos);
        REQUIRE(sql.find("UPDATE `app`.`users` t JOIN `lazyormtemp_app_users` u ON t.`id` = u.`id` SET t.`name` = u.`name` WHERE (t.`active` = true) ;") != std::string::npos);
        const auto bound = ma.buildParameterized();
        REQUIRE(bound.sql.find("UPDATE `app`.`users` t JOIN `lazyormtemp_app_users` u ON t.`id` = u.`id` SET t.`name` = u.`name` WHERE (t.`active` = ?) ;") != std::string::npos);
        REQUIRE(bound.params.size() == 3);
    }

    // BULK_UPDATE primary-key category rules: accepts negative int, uint64_t, float, bool, blob, string;
    // rejects "NULL", NaN, -0.0 vs +0.0 duplicate, and int vs string mixing.
    for (const auto &goodPkBatch : std::vector<Batch>{
             {{{"id", -5}, {"v", "a"}}, {{"id", 5}, {"v", "b"}}},
             {{{"id", std::numeric_limits<unsigned long long>::max()}, {"v", "a"}}, {{"id", 1ULL}, {"v", "b"}}},
             {{{"id", 1.5}, {"v", "a"}}, {{"id", 2.5}, {"v", "b"}}},
             {{{"id", true}, {"v", "a"}}, {{"id", false}, {"v", "b"}}},
             {{{"id", makeBlob("k1")}, {"v", "a"}}, {{"id", makeBlob("k2")}, {"v", "b"}}},
         }) {
        orm::PostgreLazy pg("items", orm::BULK_UPDATE);
        pg.setPrimaryKey("id");
        pg.setProperties(goodPkBatch);
        REQUIRE_FALSE(pg.queryString().empty());
        REQUIRE(pg.buildParameterized().params.size() == 4);
    }

    for (const auto &badPkBatch : std::vector<Batch>{
             {{{"id", "NULL"}, {"v", "a"}}},
             {{{"id", std::numeric_limits<long double>::quiet_NaN()}, {"v", "a"}}},
             {{{"id", -0.0L}, {"v", "a"}}, {{"id", +0.0L}, {"v", "b"}}},
             {{{"id", 0}, {"v", "a"}}, {{"id", std::string("0")}, {"v", "b"}}},
         }) {
        orm::MariadbLazy ma("items", orm::BULK_UPDATE);
        ma.setPrimaryKey("id");
        ma.setProperties(badPkBatch);
        requireRejectedEverywhere(ma);
    }

    // BULK_UPDATE WHERE enforces its narrower contract (rejecting raw 1-arg SQL, markers,
    // NOT BETWEEN, and non-bulk operators like <=>).
    for (const auto &badWhere : std::vector<orm::WhereFilter>{
             orm::WhereFilter("id > 0"),
             orm::WhereFilter{{"[func]LOWER(name)", "=", "lee"}},
             orm::WhereFilter{{"name", "=", "[no']other"}},
             orm::WhereFilter{{"id", "NOT BETWEEN", 1, "AND", 5}},
             orm::WhereFilter{{"id", "<=>", 1}},
         }) {
        orm::PostgreLazy pg("items", orm::BULK_UPDATE);
        pg.setPrimaryKey("id");
        pg.setProperties({{{"id", 1}, {"v", "a"}}});
        pg.setNestedWhere(badWhere);
        requireRejectedEverywhere(pg);
    }
}
