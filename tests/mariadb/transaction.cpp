#include <iostream>
#include "MariadbLazy.h"
#include "TransactionMariadb.h"


#include <catch2/catch_all.hpp>
#include <cstdint>
#include "../transaction_checks.h"

std::string transaction1() {

  LazyOrm::MariadbLazy lazyOrm;
  lazyOrm[LazyOrm::UPDATE]="student";
  lazyOrm["name"]="anya";
  lazyOrm["age"]=6;
  lazyOrm["hair"]="pink";

  LazyOrm::MariadbLazy lazyOrm2;
  lazyOrm2[LazyOrm::SELECT]="student";
  lazyOrm2<<"name"<<"age"<<"hair";

  LazyOrm::TransactionMariadb transaction;
  transaction.append(lazyOrm);
  transaction.append(lazyOrm2);

  return transaction.query_with_trim_consecutive_spaces();
}

std::string transaction2() {

  LazyOrm::MariadbLazy lazyOrm;
  lazyOrm[LazyOrm::UPDATE]="student";
  lazyOrm["name"]="anya";
  lazyOrm["age"]=6;
  lazyOrm["hair"]="pink";

  LazyOrm::MariadbLazy lazyOrm2;
  lazyOrm2[LazyOrm::SELECT]="student";
  lazyOrm2<<"name"<<"age"<<"hair";

  LazyOrm::TransactionMariadb transaction({lazyOrm,lazyOrm2});

  return transaction.query_with_trim_consecutive_spaces();
}

TEST_CASE( "Factorials are computed", "[Lazy_Transaction]" ) {

  REQUIRE( Catch::trim(transaction1()) == R"(START TRANSACTION; UPDATE student SET `age`='6',`hair`='pink',`name`='anya' ; SELECT `age`,`hair`,`name` FROM student; COMMIT;)" );
  REQUIRE( Catch::trim(transaction2()) == R"(START TRANSACTION; UPDATE student SET `age`='6',`hair`='pink',`name`='anya' ; SELECT `age`,`hair`,`name` FROM student; COMMIT;)" );
}

TEST_CASE("MariaDB transactions preserve literal and identifier whitespace", "[transaction][regression][mariadb]")
{
    TransactionChecks::preserveSql<LazyOrm::TransactionMariadb>({
        "SELECT 'hello    world';",
        "SELECT 'it''s    still    here';",
        R"(SELECT 'it\'s    still    here';)",
        R"(SELECT "hello    world", "a\"    quoted    string";)",
        R"(SELECT `a    ``quoted``    name` FROM messages;)"
    }, "START TRANSACTION;", "COMMIT;", LazyOrm::LazyTransaction::MariaDB);
}

TEST_CASE("MariaDB transactions preserve comments and multi-statement fragments", "[transaction][regression][mariadb]")
{
    TransactionChecks::preserveSql<LazyOrm::TransactionMariadb>({
        "SELECT  1 /* hello    world */; -- trailing    comment\n",
        "# first    comment\nSELECT 'second    statement';\n",
        "SELECT 'third    statement'; SELECT 'fourth    statement';"
    }, "START TRANSACTION;", "COMMIT;", LazyOrm::LazyTransaction::MariaDB);
}

TEST_CASE("MariaDB transactions preserve append and initializer-list order", "[transaction][regression][mariadb]")
{
    TransactionChecks::orderedStatements<LazyOrm::TransactionMariadb>("START TRANSACTION;", "COMMIT;");
}

TEST_CASE("MariaDB empty transactions retain their wrappers", "[transaction][regression][mariadb]")
{
    TransactionChecks::emptyTransaction<LazyOrm::TransactionMariadb>("START TRANSACTION;", "COMMIT;");
}

TEST_CASE("MariaDB transaction copies and query snapshots are independent", "[transaction][regression][mariadb]")
{
    TransactionChecks::independentCopies<LazyOrm::TransactionMariadb>("START TRANSACTION;", "COMMIT;");
}
