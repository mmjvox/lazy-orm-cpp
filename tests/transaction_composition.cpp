#include "LazyOrm.h"
#include "LazyTransaction.h"
#include "MariadbLazy.h"
#include "PostgreLazy.h"
#include "SqliteLazy.h"
#include "Transaction.h"
#include "TransactionMariadb.h"
#include "TransactionPostgre.h"
#include "TransactionSqlite.h"
#include "DbList.h"
#include <catch2/catch_all.hpp>
#include <string>
#include <utility>
#include <vector>

namespace orm = LazyOrm;

namespace {

orm::LazyOrm makeRaw(const std::string &sql)
{
    orm::LazyOrm q;
    q[orm::RAW_QUERY] = sql;
    return q;
}

} // namespace

TEST_CASE("Transactions enforce dialect-specific validity of composed child queries",
          "[phase10_2][transaction][dialect]")
{
    // 1. UPDATE with ORDER BY + scalar LIMIT: valid in MariaDB and SQLite, invalid in PostgreSQL.
    {
        orm::LazyOrm upd;
        upd[orm::UPDATE] = "items";
        upd["status"] = "done";
        upd[orm::WHERE] = {{"active", true}};
        upd[orm::ORDERBY_DESC] = "id";
        upd[orm::LIMIT] = 1;

        orm::TransactionMariadb txMaria({upd});
        orm::TransactionSqlite txSqlite({upd});
        orm::TransactionPostgre txPg({upd});
        orm::LazyTransaction txGen({upd});

        REQUIRE(txMaria.queryString() ==
                "START TRANSACTION; UPDATE items SET `status`='done' WHERE (`active` = true) ORDER BY `id` DESC LIMIT 1 ; COMMIT;");
        REQUIRE(txSqlite.queryString() ==
                "BEGIN TRANSACTION; UPDATE items SET `status`='done' WHERE (`active` = true) ORDER BY `id` DESC LIMIT 1 ; COMMIT;");
        REQUIRE(txPg.queryString().empty());
        REQUIRE(txPg.queryStringWithoutBegining().empty());

        REQUIRE(txGen.queryString(orm::LazyTransaction::MariaDB) == txMaria.queryString());
        REQUIRE(txGen.queryString(orm::LazyTransaction::Sqlite3) == txSqlite.queryString());
        REQUIRE(txGen.queryString(orm::LazyTransaction::Postgres).empty());
    }

    // 2. Empty INSERT: valid in MariaDB, rejected in PostgreSQL and SQLite.
    {
        orm::LazyOrm emptyIns;
        emptyIns[orm::INSERT] = "logs";

        orm::TransactionMariadb txMaria({emptyIns});
        orm::TransactionPostgre txPg({emptyIns});
        orm::TransactionSqlite txSqlite({emptyIns});
        REQUIRE(txMaria.queryString() == "START TRANSACTION; INSERT INTO logs () VALUES () ; COMMIT;");
        REQUIRE(txPg.queryString().empty());
        REQUIRE(txSqlite.queryString().empty());
    }

    // 3. WHERE IN with empty DbList: valid in SQLite, rejected in MariaDB and PostgreSQL.
    {
        orm::LazyOrm emptyIn;
        emptyIn[orm::SELECT] = "items";
        emptyIn << "id";
        emptyIn[orm::WHERE] = {{"id", "IN", orm::DbList{}}};

        orm::TransactionMariadb txMaria({makeRaw("SELECT 1;"), emptyIn});
        orm::TransactionPostgre txPg({makeRaw("SELECT 1;"), emptyIn});
        orm::TransactionSqlite txSqlite({makeRaw("SELECT 1;"), emptyIn});

        REQUIRE(txMaria.queryString().empty());
        REQUIRE(txPg.queryString().empty());
        REQUIRE(txSqlite.queryString() ==
                "BEGIN TRANSACTION; SELECT 1; SELECT `id` FROM items WHERE (`id` IN ()) ; COMMIT;");
    }

    // 4. Backslash string literal: valid in PostgreSQL and SQLite, rejected in MariaDB.
    {
        orm::LazyOrm bsInsert;
        bsInsert[orm::INSERT] = "notes";
        bsInsert["body"] = R"(path\to\file)";

        orm::TransactionMariadb txMaria({bsInsert});
        orm::TransactionPostgre txPg({bsInsert});
        orm::TransactionSqlite txSqlite({bsInsert});

        REQUIRE(txMaria.queryString().empty());
        REQUIRE(txPg.queryString() ==
                R"(BEGIN TRANSACTION; INSERT INTO notes ("body") VALUES ('path\to\file') ; COMMIT TRANSACTION;)");
        REQUIRE(txSqlite.queryString() ==
                R"(BEGIN TRANSACTION; INSERT INTO notes (`body`) VALUES ('path\to\file') ; COMMIT;)");
    }
}

TEST_CASE("Transactions compose multi-statement BULK_UPDATE with other queries and fail closed on invalid batches",
          "[phase10_2][transaction][bulk_update]")
{
    orm::LazyOrm bulk;
    bulk[orm::BULK_UPDATE] = "users";
    bulk[orm::PrimaryKey] = "id";
    bulk.setProperties({{{"id", 1}, {"name", "Lee"}}});
    bulk[orm::WHERE] = {{"active", true}};

    orm::LazyOrm audit;
    audit[orm::INSERT] = "audit";
    audit["event"] = "bulk_sync";

    orm::TransactionMariadb txMaria({bulk, audit});
    orm::TransactionPostgre txPg({bulk, audit});
    orm::TransactionSqlite txSqlite({bulk, audit});

    REQUIRE(txMaria.queryString().find("START TRANSACTION; DROP TEMPORARY TABLE IF EXISTS `lazyormtemp_users`;") == 0);
    REQUIRE(txMaria.queryString().find("INSERT INTO audit (`event`) VALUES ('bulk_sync') ; COMMIT;") != std::string::npos);

    REQUIRE(txPg.queryString().find("BEGIN TRANSACTION; DROP TABLE IF EXISTS pg_temp.\"lazyormtemp_users\";") == 0);
    REQUIRE(txPg.queryString().find("INSERT INTO audit (\"event\") VALUES ('bulk_sync') ; COMMIT TRANSACTION;") != std::string::npos);

    REQUIRE(txSqlite.queryString().find("BEGIN TRANSACTION; DROP TABLE IF EXISTS temp.`lazyormtemp_users`;") == 0);
    REQUIRE(txSqlite.queryString().find("INSERT INTO audit (`event`) VALUES ('bulk_sync') ; COMMIT;") != std::string::npos);

    // Invalid BULK_UPDATE (missing PrimaryKey) fails the entire transaction.
    orm::LazyOrm badBulk;
    badBulk[orm::BULK_UPDATE] = "users";
    badBulk.setProperties({{{"id", 1}, {"name", "Lee"}}});
    orm::LazyTransaction txBad({audit, badBulk});
    for (const auto dbms : {orm::LazyTransaction::MariaDB, orm::LazyTransaction::Postgres, orm::LazyTransaction::Sqlite3}) {
        REQUIRE(txBad.queryString(dbms).empty());
        REQUIRE(txBad.queryStringWithoutBegining(dbms).empty());
    }
}

TEST_CASE("Transactions support move semantics, base polymorphic assignment, and concrete builder conversions",
          "[phase10_2][transaction][lifetime]")
{
    // Concrete dialect builders convert implicitly to LazyOrm when appended/initialized.
    orm::MariadbLazy ma("items", orm::INSERT);
    ma["name"] = "from_maria";
    orm::PostgreLazy pg("items", orm::SELECT);
    pg << "id";

    orm::TransactionSqlite txSqlite({ma, pg});
    REQUIRE(txSqlite.queryString() ==
            "BEGIN TRANSACTION; INSERT INTO items (`name`) VALUES ('from_maria') ; SELECT `id` FROM items; COMMIT;");

    // Polymorphic Transaction& assignment and query_with_trim_consecutive_spaces() through base reference.
    orm::TransactionMariadb txMaria;
    orm::Transaction &baseDest = txMaria;
    const orm::Transaction &baseSrc = txSqlite;
    baseDest = baseSrc;
    REQUIRE(baseDest.queries().size() == 2);
    REQUIRE(baseDest.queryString() ==
            "START TRANSACTION; INSERT INTO items (`name`) VALUES ('from_maria') ; SELECT `id` FROM items; COMMIT;");
    REQUIRE(baseDest.query_with_trim_consecutive_spaces() == baseDest.queryString());

    // Rvalue construction and assignment on concrete transactions with user-declared
    // copy assignment preserve valid, independent, reusable source and destination state.
    orm::TransactionPostgre srcPg({makeRaw("SELECT 1;")});
    orm::TransactionPostgre movedCtor(std::move(srcPg));
    REQUIRE(movedCtor.queries().size() == 1);
    REQUIRE(movedCtor.queryString() == "BEGIN TRANSACTION; SELECT 1; COMMIT TRANSACTION;");
    srcPg.append(makeRaw("SELECT 2;"));
    REQUIRE(movedCtor.queryString() == "BEGIN TRANSACTION; SELECT 1; COMMIT TRANSACTION;");
    REQUIRE(srcPg.queries().size() == 2);

    orm::TransactionPostgre movedAssign({makeRaw("SELECT 9;")});
    movedAssign = std::move(movedCtor);
    REQUIRE(movedAssign.queries().size() == 1);
    REQUIRE(movedAssign.queryString() == "BEGIN TRANSACTION; SELECT 1; COMMIT TRANSACTION;");

    // LazyTransaction self-assignment, move, and empty replacement.
    orm::LazyTransaction lazy({makeRaw("SELECT 1;")});
    lazy = lazy;
    REQUIRE(lazy.queryString(orm::LazyTransaction::Postgres) ==
            "BEGIN TRANSACTION; SELECT 1; COMMIT TRANSACTION;");

    orm::LazyTransaction lazyMoved(std::move(lazy));
    REQUIRE(lazyMoved.queryStringWithoutBegining(orm::LazyTransaction::MariaDB) == "SELECT 1; ");
    lazyMoved = orm::LazyTransaction{};
    REQUIRE(lazyMoved.queries().empty());
    REQUIRE(lazyMoved.queryStringWithoutBegining(orm::LazyTransaction::Sqlite3).empty());
    REQUIRE(lazyMoved.queryString(orm::LazyTransaction::Sqlite3) == "BEGIN TRANSACTION; COMMIT;");
}
