#include "query_builder_checks.h"
#include "LazyOrm.h"
#include "MariadbLazy.h"
#include "PostgreLazy.h"
#include "SqliteLazy.h"
#include <catch2/catch_all.hpp>
#include <limits>
#include <string>
#include <vector>

namespace orm = LazyOrm;
using QueryBuilderChecks::dialectSql;
using QueryBuilderChecks::requireQuery;
using Value = orm::DbVariant;
using Batch = std::list<std::map<Value, Value>>;

namespace {

template<class Query>
void requireEmptyEverywhere(const Query &query)
{
    REQUIRE(query.queryString().empty());
    REQUIRE(query.query_with_trim_consecutive_spaces().empty());
    const auto bound = query.buildParameterized();
    REQUIRE(bound.sql.empty());
    REQUIRE(bound.params.empty());
}

} // namespace

TEST_CASE("INSERT and INSERT_IGNORE enforce dialect-specific quoting, RETURNING, and empty-row rules",
          "[regression][dialect][insert][insert_ignore]")
{
    // SQLite accepts both double quotes and backticks for identifiers.
    // By documented legacy contract (Phase 7/8), SqliteLazy::insert_ignore_query()
    // keeps double quotes via forceDoubleQuote=true, while buildParameterized()
    // and all other SQLite write operations (INSERT, UPDATE, INSERT_UPDATE,
    // BULK_INSERT, BULK_UPDATE) use backticks; each path escapes its delimiter.
    {
        orm::SqliteLazy sqlite("users", orm::INSERT_IGNORE);
        sqlite.setProperties({{"id", 7}, {"name", "Lee"}});
        REQUIRE(sqlite.queryString() == R"(INSERT OR IGNORE INTO users ("id","name") VALUES ('7','Lee') ;)");
        const auto bound = sqlite.buildParameterized();
        REQUIRE(bound.sql == "INSERT OR IGNORE INTO users (`id`,`name`) VALUES (?,?) ;");
        REQUIRE(bound.params.size() == 2);
        REQUIRE(bound.params[0].toLongLong() == 7);
        REQUIRE(bound.params[1].toString() == "Lee");

        orm::SqliteLazy quoted("users", orm::INSERT_IGNORE);
        quoted["a\"b"] = 1;
        quoted["c`d"] = 2;
        REQUIRE(quoted.queryString() == R"(INSERT OR IGNORE INTO users ("a""b","c`d") VALUES ('1','2') ;)");
        REQUIRE(quoted.buildParameterized().sql == "INSERT OR IGNORE INTO users (`a\"b`,`c``d`) VALUES (?,?) ;");

        orm::SqliteLazy normalInsert("users", orm::INSERT);
        normalInsert.setProperties({{"id", 7}, {"name", "Lee"}});
        requireQuery(normalInsert, false,
                     "INSERT INTO users (`id`,`name`) VALUES ('7','Lee') ;",
                     "INSERT INTO users (`id`,`name`) VALUES (?,?) ;",
                     {7, "Lee"});
    }

    // MariaDB regular INSERT_IGNORE uses backticks and INSERT IGNORE INTO.
    {
        orm::MariadbLazy maria("users", orm::INSERT_IGNORE);
        maria.setProperties({{"id", 7}, {"name", "Lee"}});
        requireQuery(maria, false,
                     "INSERT IGNORE INTO users (`id`,`name`) VALUES ('7','Lee') ;",
                     "INSERT IGNORE INTO users (`id`,`name`) VALUES (?,?) ;",
                     {7, "Lee"});
    }

    // PostgreSQL INSERT with PrimaryKey emits RETURNING in both regular and parameterized SQL.
    {
        orm::PostgreLazy postgre("users", orm::INSERT);
        postgre["name"] = "Lee";
        postgre.setPrimaryKey("id");
        requireQuery(postgre, true,
                     R"(INSERT INTO users ("name") VALUES ('Lee')  returning id;)",
                     R"(INSERT INTO users ("name") VALUES ($1)  returning id;)",
                     {"Lee"});

        orm::PostgreLazy ignoreNoPk("users", orm::INSERT_IGNORE);
        ignoreNoPk["name"] = "Lee";
        requireQuery(ignoreNoPk, true,
                     R"(INSERT INTO users ("name") VALUES ('Lee') ON CONFLICT DO NOTHING;)",
                     R"(INSERT INTO users ("name") VALUES ($1) ON CONFLICT DO NOTHING;)",
                     {"Lee"});
    }

    // Empty property maps are accepted on MariaDB but rejected on PostgreSQL and SQLite.
    for (const auto type : {orm::INSERT, orm::INSERT_IGNORE}) {
        CAPTURE(type);
        orm::MariadbLazy maria("users", type);
        const std::string expected = type == orm::INSERT
            ? "INSERT INTO users () VALUES () ;"
            : "INSERT IGNORE INTO users () VALUES () ;";
        requireQuery(maria, false, expected, expected, {});

        orm::PostgreLazy postgre("users", type);
        requireEmptyEverywhere(postgre);

        orm::SqliteLazy sqlite("users", type);
        requireEmptyEverywhere(sqlite);
    }
}

TEST_CASE("INSERT_UPDATE handles missing UniqueKeys, missing [update] keys, and multiple UniqueKeys",
          "[regression][dialect][insert_update]")
{
    // PostgreSQL and SQLite omit ON CONFLICT ... DO UPDATE when UniqueKeys is empty,
    // and buildParameterized() must not bind skipped [update] values.
    {
        orm::PostgreLazy pg("users", orm::INSERT_UPDATE);
        pg["id"] = 7;
        pg["name"] = "inserted";
        pg["[update]name"] = "updated";
        requireQuery(pg, true,
                     R"(INSERT INTO users ("id","name") VALUES ('7','inserted') ;)",
                     R"(INSERT INTO users ("id","name") VALUES ($1,$2) ;)",
                     {7, "inserted"});

        orm::SqliteLazy sq("users", orm::INSERT_UPDATE);
        sq["id"] = 7;
        sq["name"] = "inserted";
        sq["[update]name"] = "updated";
        requireQuery(sq, false,
                     "INSERT INTO users (`id`,`name`) VALUES ('7','inserted') ;",
                     "INSERT INTO users (`id`,`name`) VALUES (?,?) ;",
                     {7, "inserted"});
    }

    // All three dialects omit the upsert clause when no [update] keys are provided.
    {
        orm::MariadbLazy ma("users", orm::INSERT_UPDATE);
        ma["id"] = 7;
        ma["name"] = "inserted";
        requireQuery(ma, false,
                     "INSERT INTO users (`id`,`name`) VALUES ('7','inserted') ;",
                     "INSERT INTO users (`id`,`name`) VALUES (?,?) ;",
                     {7, "inserted"});

        orm::PostgreLazy pg("users", orm::INSERT_UPDATE);
        pg[orm::UniqueKeys] = {"id"};
        pg["id"] = 7;
        pg["name"] = "inserted";
        requireQuery(pg, true,
                     R"(INSERT INTO users ("id","name") VALUES ('7','inserted') ;)",
                     R"(INSERT INTO users ("id","name") VALUES ($1,$2) ;)",
                     {7, "inserted"});

        orm::SqliteLazy sq("users", orm::INSERT_UPDATE);
        sq[orm::UniqueKeys] = {"id"};
        sq["id"] = 7;
        sq["name"] = "inserted";
        requireQuery(sq, false,
                     "INSERT INTO users (`id`,`name`) VALUES ('7','inserted') ;",
                     "INSERT INTO users (`id`,`name`) VALUES (?,?) ;",
                     {7, "inserted"});
    }

    // Multiple UniqueKeys and embedded backtick escaping in SQLite buildParameterized().
    {
        orm::PostgreLazy pg("users", orm::INSERT_UPDATE);
        pg[orm::UniqueKeys] = {"tenant_id", "email"};
        pg["tenant_id"] = 3;
        pg["email"] = "a@b.c";
        pg["name"] = "Lee";
        pg["[update]name"] = "Updated";
        requireQuery(pg, true,
                     R"(INSERT INTO users ("email","name","tenant_id") VALUES ('a@b.c','Lee','3') ON CONFLICT ("tenant_id","email") DO UPDATE SET "name"='Updated';)",
                     R"(INSERT INTO users ("email","name","tenant_id") VALUES ($1,$2,$3) ON CONFLICT ("tenant_id","email") DO UPDATE SET "name"=$4;)",
                     {"a@b.c", "Lee", 3, "Updated"});

        orm::SqliteLazy sq("users", orm::INSERT_UPDATE);
        sq[orm::UniqueKeys] = {"tenant`id", "email"};
        sq["tenant`id"] = 3;
        sq["email"] = "a@b.c";
        sq["name"] = "Lee";
        sq["[update]name"] = "Updated";
        requireQuery(sq, false,
                     "INSERT INTO users (`email`,`name`,`tenant``id`) VALUES ('a@b.c','Lee','3') ON CONFLICT (`tenant``id`,`email`) DO UPDATE SET `name`='Updated';",
                     "INSERT INTO users (`email`,`name`,`tenant``id`) VALUES (?,?,?) ON CONFLICT (`tenant``id`,`email`) DO UPDATE SET `name`=?;",
                     {"a@b.c", "Lee", 3, "Updated"});
    }

    // Only [update] keys without insertable columns: accepted on MariaDB, rejected on PostgreSQL and SQLite.
    {
        orm::MariadbLazy ma("users", orm::INSERT_UPDATE);
        ma["[update]name"] = "updated";
        requireQuery(ma, false,
                     "INSERT INTO users () VALUES () ON DUPLICATE KEY UPDATE `name`='updated';",
                     "INSERT INTO users () VALUES () ON DUPLICATE KEY UPDATE `name`=?;",
                     {"updated"});

        orm::PostgreLazy pg("users", orm::INSERT_UPDATE);
        pg[orm::UniqueKeys] = {"id"};
        pg["[update]name"] = "updated";
        requireEmptyEverywhere(pg);

        orm::SqliteLazy sq("users", orm::INSERT_UPDATE);
        sq[orm::UniqueKeys] = {"id"};
        sq["[update]name"] = "updated";
        requireEmptyEverywhere(sq);
    }
}

TEST_CASE("UPDATE and DELETE support unconditional queries and dialect-specific ORDER BY / LIMIT rules",
          "[regression][dialect][update][delete]")
{
    for (const auto dbms : {orm::LazyOrm::MariaDB, orm::LazyOrm::Postgres, orm::LazyOrm::Sqlite3}) {
        const bool pg = dbms == orm::LazyOrm::Postgres;
        orm::LazyOrm upd;
        upd[orm::UPDATE] = "items";
        upd["name"] = "all";
        REQUIRE(upd.queryString(dbms) == dialectSql("UPDATE items SET `name`='all' ;", pg));
        const auto updBound = upd.buildParameterized(dbms);
        REQUIRE(updBound.sql == dialectSql("UPDATE items SET `name`=? ;", pg, true));
        REQUIRE(updBound.params == std::vector<Value>{"all"});

        orm::LazyOrm del;
        del[orm::DELETE] = "items";
        REQUIRE(del.queryString(dbms) == "DELETE FROM items ;");
        const auto delBound = del.buildParameterized(dbms);
        REQUIRE(delBound.sql == "DELETE FROM items ;");
        REQUIRE(delBound.params.empty());
    }

    // MariaDB accepts LIMIT alone on UPDATE/DELETE, but rejects 2-element LIMIT.
    for (const auto type : {orm::UPDATE, orm::DELETE}) {
        orm::MariadbLazy ma("items", type);
        if (type == orm::UPDATE) ma["v"] = 1;
        ma[orm::LIMIT] = 5;
        requireQuery(ma, false,
                     type == orm::UPDATE ? "UPDATE items SET `v`='1' LIMIT 5 ;" : "DELETE FROM items LIMIT 5 ;",
                     type == orm::UPDATE ? "UPDATE items SET `v`=? LIMIT ? ;" : "DELETE FROM items LIMIT ? ;",
                     type == orm::UPDATE ? std::vector<Value>{1, 5} : std::vector<Value>{5});
        ma[orm::LIMIT] = {{5, 2}};
        requireEmptyEverywhere(ma);
    }

    // SQLite accepts LIMIT alone (scalar or 2-element) and ORDER BY + 2-element LIMIT,
    // while rejecting ORDER BY without LIMIT.
    for (const auto type : {orm::UPDATE, orm::DELETE}) {
        orm::SqliteLazy sq("items", type);
        if (type == orm::UPDATE) sq["v"] = 1;
        sq[orm::LIMIT] = 5;
        requireQuery(sq, false,
                     type == orm::UPDATE ? "UPDATE items SET `v`='1' LIMIT 5 ;" : "DELETE FROM items LIMIT 5 ;",
                     type == orm::UPDATE ? "UPDATE items SET `v`=? LIMIT ? ;" : "DELETE FROM items LIMIT ? ;",
                     type == orm::UPDATE ? std::vector<Value>{1, 5} : std::vector<Value>{5});

        sq[orm::ORDERBY_ASC] = "id";
        sq[orm::LIMIT] = {{5, 2}};
        requireQuery(sq, false,
                     type == orm::UPDATE
                         ? "UPDATE items SET `v`='1' ORDER BY `id` ASC LIMIT 5 OFFSET 2 ;"
                         : "DELETE FROM items ORDER BY `id` ASC LIMIT 5 OFFSET 2 ;",
                     type == orm::UPDATE
                         ? "UPDATE items SET `v`=? ORDER BY `id` ASC LIMIT ? OFFSET ? ;"
                         : "DELETE FROM items ORDER BY `id` ASC LIMIT ? OFFSET ? ;",
                     type == orm::UPDATE ? std::vector<Value>{1, 5, 2} : std::vector<Value>{5, 2});

        sq[orm::LIMIT] = "2, 5";
        requireQuery(sq, false,
                     type == orm::UPDATE
                         ? "UPDATE items SET `v`='1' ORDER BY `id` ASC LIMIT 2, 5 ;"
                         : "DELETE FROM items ORDER BY `id` ASC LIMIT 2, 5 ;",
                     type == orm::UPDATE
                         ? "UPDATE items SET `v`=? ORDER BY `id` ASC LIMIT ? OFFSET ? ;"
                         : "DELETE FROM items ORDER BY `id` ASC LIMIT ? OFFSET ? ;",
                     type == orm::UPDATE ? std::vector<Value>{1, 5, 2} : std::vector<Value>{5, 2});

        sq[orm::LIMIT] = orm::FilterVariant{};
        requireEmptyEverywhere(sq);
    }

    // PostgreSQL rejects ORDER BY or LIMIT on UPDATE/DELETE in both regular and parameterized paths.
    for (const auto type : {orm::UPDATE, orm::DELETE}) {
        orm::PostgreLazy pg("items", type);
        if (type == orm::UPDATE) pg["v"] = 1;
        pg[orm::LIMIT] = 1;
        requireEmptyEverywhere(pg);
        pg[orm::LIMIT] = orm::FilterVariant{};
        pg[orm::ORDERBY] = "id";
        requireEmptyEverywhere(pg);
    }
}

TEST_CASE("SELECT COUNT_PROPS, arrow aliases, schema-qualified tables, COUNT, and CONTAINS work across dialects",
          "[regression][dialect][select][count][contains]")
{
    // COUNT_PROPS alone (no regular columns), including [DISTINCT] and *.
    for (const auto dbms : {orm::LazyOrm::MariaDB, orm::LazyOrm::Postgres, orm::LazyOrm::Sqlite3}) {
        const bool pg = dbms == orm::LazyOrm::Postgres;
        orm::LazyOrm q;
        q[orm::SELECT] = "app.users";
        q[orm::COUNT_PROPS] = {"*", "[DISTINCT]email", "id as total"};
        const std::string expected = pg
            ? R"(SELECT COUNT(*),COUNT(DISTINCT "email"),COUNT("id" as "total") FROM app.users;)"
            : "SELECT COUNT(*),COUNT(DISTINCT `email`),COUNT(`id` as 'total') FROM app.users;";
        REQUIRE(q.queryString(dbms) == expected);
        const auto bound = q.buildParameterized(dbms);
        REQUIRE(bound.sql == expected);
        REQUIRE(bound.params.empty());
    }

    // SELECT projection aliases via '->' and case-insensitive 'AS', plus schema-qualified tables.
    for (const auto dbms : {orm::LazyOrm::MariaDB, orm::LazyOrm::Postgres, orm::LazyOrm::Sqlite3}) {
        const bool pg = dbms == orm::LazyOrm::Postgres;
        orm::LazyOrm q;
        q[orm::SELECT] = "app.users";
        q << "id -> user_id" << "name AS display_name" << "* as all_cols";
        const std::string expected = pg
            ? R"(SELECT "*" as "all_cols","id" as "user_id","name" as "display_name" FROM app.users;)"
            : "SELECT `*` as 'all_cols',`id` as 'user_id',`name` as 'display_name' FROM app.users;";
        REQUIRE(q.queryString(dbms) == expected);
        REQUIRE(q.buildParameterized(dbms).sql == expected);
    }

    // Schema-qualified tables across INSERT, UPDATE, DELETE, BULK_INSERT, COUNT, and CONTAINS.
    for (const auto dbms : {orm::LazyOrm::MariaDB, orm::LazyOrm::Postgres, orm::LazyOrm::Sqlite3}) {
        const bool pg = dbms == orm::LazyOrm::Postgres;

        orm::LazyOrm ins;
        ins[orm::INSERT] = "app.users";
        ins["name"] = "Lee";
        REQUIRE(ins.queryString(dbms) == dialectSql("INSERT INTO app.users (`name`) VALUES ('Lee') ;", pg));
        REQUIRE(ins.buildParameterized(dbms).sql == dialectSql("INSERT INTO app.users (`name`) VALUES (?) ;", pg, true));

        orm::LazyOrm bulk;
        bulk[orm::BULK_INSERT] = "app.users";
        bulk.setProperties({{{"id", 1}}, {{"id", 2}}});
        REQUIRE(bulk.queryString(dbms) == dialectSql("INSERT INTO app.users (`id`) VALUES ('1'),('2') ;", pg));
        REQUIRE(bulk.buildParameterized(dbms).sql == dialectSql("INSERT INTO app.users (`id`) VALUES (?),(?) ;", pg, true));

        orm::LazyOrm cnt;
        cnt[orm::COUNT] = "app.users";
        REQUIRE(cnt.queryString(dbms) == R"(SELECT COUNT(*) AS "count" FROM app.users;)");
        REQUIRE(cnt.buildParameterized(dbms).sql == R"(SELECT COUNT(*) AS "count" FROM app.users;)");
        REQUIRE(cnt.buildParameterized(dbms).params.empty());

        orm::LazyOrm ex;
        ex[orm::CONTAINS] = "app.users";
        REQUIRE(ex.queryString(dbms) == R"(SELECT CASE WHEN COUNT(*) > 0 THEN TRUE ELSE FALSE END AS "contains" FROM app.users;)");
        REQUIRE(ex.buildParameterized(dbms).sql == R"(SELECT CASE WHEN COUNT(*) > 0 THEN TRUE ELSE FALSE END AS "contains" FROM app.users;)");
        REQUIRE(ex.buildParameterized(dbms).params.empty());

        // Invalid WHERE propagates failure to COUNT and CONTAINS.
        cnt[orm::WHERE] = {{"id", "= 1 OR 1=1", 1}};
        ex[orm::WHERE] = {{"id", "= 1 OR 1=1", 1}};
        REQUIRE(cnt.queryString(dbms).empty());
        REQUIRE(cnt.buildParameterized(dbms).sql.empty());
        REQUIRE(ex.queryString(dbms).empty());
        REQUIRE(ex.buildParameterized(dbms).sql.empty());
    }
}

TEST_CASE("UNDEFINED, INIT, and trim_consecutive_spaces preserve documented contracts",
          "[regression][api][state]")
{
    for (const auto type : {orm::UNDEFINED, orm::INIT}) {
        orm::MariadbLazy ma("users", type);
        orm::PostgreLazy pg("users", type);
        orm::SqliteLazy sq("users", type);
        requireEmptyEverywhere(ma);
        requireEmptyEverywhere(pg);
        requireEmptyEverywhere(sq);

        orm::LazyOrm gen;
        gen[type] = "users";
        for (const auto dbms : {orm::LazyOrm::MariaDB, orm::LazyOrm::Postgres, orm::LazyOrm::Sqlite3}) {
            REQUIRE(gen.queryString(dbms).empty());
            REQUIRE(gen.buildParameterized(dbms).sql.empty());
            REQUIRE(gen.buildParameterized(dbms).params.empty());
        }
    }

    std::string text = "SELECT   `id`   FROM    users  ;";
    orm::AbstractLazy::trim_consecutive_spaces(text);
    REQUIRE(text == "SELECT `id` FROM users ;");

    std::string untouched = "SELECT\t\t1\n\n;";
    orm::AbstractLazy::trim_consecutive_spaces(untouched);
    REQUIRE(untouched == "SELECT\t\t1\n\n;");

    std::string empty;
    orm::AbstractLazy::trim_consecutive_spaces(empty);
    REQUIRE(empty.empty());
}
