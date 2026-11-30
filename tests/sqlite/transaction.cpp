#include <iostream>
#include "SqliteLazy.h"
#include "TransactionSqlite.h"


#include <catch2/catch_all.hpp>
#include <cstdint>
#include "../transaction_checks.h"

std::string transaction1() {

  LazyOrm::SqliteLazy lazyOrm;
  lazyOrm[LazyOrm::UPDATE]="student";
  lazyOrm["name"]="anya";
  lazyOrm["age"]=6;
  lazyOrm["hair"]="pink";

  LazyOrm::SqliteLazy lazyOrm2;
  lazyOrm2[LazyOrm::SELECT]="student";
  lazyOrm2<<"name"<<"age"<<"hair";

  LazyOrm::TransactionSqlite transaction;
  transaction.append(lazyOrm);
  transaction.append(lazyOrm2);

  return transaction.query_with_trim_consecutive_spaces();
}

std::string transaction2() {

  LazyOrm::SqliteLazy lazyOrm;
  lazyOrm[LazyOrm::UPDATE]="student";
  lazyOrm["name"]="anya";
  lazyOrm["age"]=6;
  lazyOrm["hair"]="pink";

  LazyOrm::SqliteLazy lazyOrm2;
  lazyOrm2[LazyOrm::SELECT]="student";
  lazyOrm2<<"name"<<"age"<<"hair";

  LazyOrm::TransactionSqlite transaction({lazyOrm,lazyOrm2});

  return transaction.query_with_trim_consecutive_spaces();
}

TEST_CASE( "Factorials are computed", "[Lazy_Transaction]" ) {

  REQUIRE( Catch::trim(transaction1()) == R"(BEGIN TRANSACTION; UPDATE student SET `age`='6',`hair`='pink',`name`='anya' ; SELECT `age`,`hair`,`name` FROM student; COMMIT;)" );
  REQUIRE( Catch::trim(transaction2()) == R"(BEGIN TRANSACTION; UPDATE student SET `age`='6',`hair`='pink',`name`='anya' ; SELECT `age`,`hair`,`name` FROM student; COMMIT;)" );
}

TEST_CASE("SQLite transactions preserve literal and identifier whitespace", "[transaction][regression][sqlite]")
{
    TransactionChecks::preserveSql<LazyOrm::TransactionSqlite>({
        "SELECT 'hello    world';",
        "SELECT 'it''s    still    here';",
        R"(SELECT "a    ""quoted""    name" FROM messages;)",
        R"(SELECT `a    ``quoted``    name` FROM messages;)",
        "SELECT [a    name] FROM messages;"
    }, "BEGIN TRANSACTION;", "COMMIT;", LazyOrm::LazyTransaction::Sqlite3);
}

TEST_CASE("SQLite transactions preserve comments and multi-statement fragments", "[transaction][regression][sqlite]")
{
    TransactionChecks::preserveSql<LazyOrm::TransactionSqlite>({
        "SELECT  1 /* hello    world */; -- trailing    comment\n",
        "-- first    comment\nSELECT 'second    statement';\n",
        "SELECT 'third    statement'; SELECT 'fourth    statement';"
    }, "BEGIN TRANSACTION;", "COMMIT;", LazyOrm::LazyTransaction::Sqlite3);
}

TEST_CASE("SQLite transactions preserve append and initializer-list order", "[transaction][regression][sqlite]")
{
    TransactionChecks::orderedStatements<LazyOrm::TransactionSqlite>("BEGIN TRANSACTION;", "COMMIT;");
}

TEST_CASE("SQLite empty transactions retain their wrappers", "[transaction][regression][sqlite]")
{
    TransactionChecks::emptyTransaction<LazyOrm::TransactionSqlite>("BEGIN TRANSACTION;", "COMMIT;");
}

TEST_CASE("SQLite transaction copies and query snapshots are independent", "[transaction][regression][sqlite]")
{
    TransactionChecks::independentCopies<LazyOrm::TransactionSqlite>("BEGIN TRANSACTION;", "COMMIT;");
}
