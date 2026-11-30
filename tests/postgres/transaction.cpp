#include <iostream>
#include "PostgreLazy.h"
#include "TransactionPostgre.h"


#include <catch2/catch_all.hpp>
#include <cstdint>
#include "../transaction_checks.h"

std::string transaction1() {

  LazyOrm::PostgreLazy lazyOrm;
  lazyOrm[LazyOrm::UPDATE]="student";
  lazyOrm["name"]="anya";
  lazyOrm["age"]=6;
  lazyOrm["hair"]="pink";

  LazyOrm::PostgreLazy lazyOrm2;
  lazyOrm2[LazyOrm::SELECT]="student";
  lazyOrm2<<"name"<<"age"<<"hair";

  LazyOrm::TransactionPostgre transaction;
  transaction.append(lazyOrm);
  transaction.append(lazyOrm2);

  return transaction.query_with_trim_consecutive_spaces();
}

std::string transaction2() {

  LazyOrm::PostgreLazy lazyOrm;
  lazyOrm[LazyOrm::UPDATE]="student";
  lazyOrm["name"]="anya";
  lazyOrm["age"]=6;
  lazyOrm["hair"]="pink";

  LazyOrm::PostgreLazy lazyOrm2;
  lazyOrm2[LazyOrm::SELECT]="student";
  lazyOrm2<<"name"<<"age"<<"hair";

  LazyOrm::TransactionPostgre transaction({lazyOrm,lazyOrm2});

  return transaction.query_with_trim_consecutive_spaces();
}

TEST_CASE( "Factorials are computed", "[Lazy_Transaction]" ) {

  REQUIRE( Catch::trim(transaction1()) == R"(BEGIN TRANSACTION; UPDATE student SET "age"='6',"hair"='pink',"name"='anya' ; SELECT "age","hair","name" FROM student; COMMIT TRANSACTION;)" );
  REQUIRE( Catch::trim(transaction2()) == R"(BEGIN TRANSACTION; UPDATE student SET "age"='6',"hair"='pink',"name"='anya' ; SELECT "age","hair","name" FROM student; COMMIT TRANSACTION;)" );
}

TEST_CASE("PostgreSQL transactions preserve literal and identifier whitespace", "[transaction][regression][postgres]")
{
    TransactionChecks::preserveSql<LazyOrm::TransactionPostgre>({
        "SELECT 'hello    world';",
        "SELECT 'it''s    still    here';",
        R"(SELECT E'it\'s    still    here';)",
        R"(SELECT "a    ""quoted""    name" FROM messages;)",
        "SELECT $tag$hello    'quoted'    world$tag$;"
    }, "BEGIN TRANSACTION;", "COMMIT TRANSACTION;", LazyOrm::LazyTransaction::Postgres);
}

TEST_CASE("PostgreSQL transactions preserve comments and multi-statement fragments", "[transaction][regression][postgres]")
{
    TransactionChecks::preserveSql<LazyOrm::TransactionPostgre>({
        "SELECT  1 /* hello    world */; -- trailing    comment\n",
        "SELECT 2 /* outer    /* nested    comment */    end */;",
        "SELECT 'third    statement'; SELECT 'fourth    statement';"
    }, "BEGIN TRANSACTION;", "COMMIT TRANSACTION;", LazyOrm::LazyTransaction::Postgres);
}

TEST_CASE("PostgreSQL transactions preserve append and initializer-list order", "[transaction][regression][postgres]")
{
    TransactionChecks::orderedStatements<LazyOrm::TransactionPostgre>("BEGIN TRANSACTION;", "COMMIT TRANSACTION;");
}

TEST_CASE("PostgreSQL empty transactions retain their wrappers", "[transaction][regression][postgres]")
{
    TransactionChecks::emptyTransaction<LazyOrm::TransactionPostgre>("BEGIN TRANSACTION;", "COMMIT TRANSACTION;");
}

TEST_CASE("PostgreSQL transaction copies and query snapshots are independent", "[transaction][regression][postgres]")
{
    TransactionChecks::independentCopies<LazyOrm::TransactionPostgre>("BEGIN TRANSACTION;", "COMMIT TRANSACTION;");
}
