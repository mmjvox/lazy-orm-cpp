#include "LazyOrm.h"
#include "LazyTransaction.h"
#include "TransactionMariadb.h"
#include <iostream>


#include <catch2/catch_all.hpp>
#include <cstdint>
#include "../transaction_checks.h"

std::string transaction1() {

  LazyOrm::LazyOrm lazyOrm;
  lazyOrm[LazyOrm::UPDATE]="student";
  lazyOrm["name"]="anya";
  lazyOrm["age"]=6;
  lazyOrm["hair"]="pink";

  LazyOrm::LazyOrm lazyOrm2;
  lazyOrm2[LazyOrm::SELECT]="student";
  lazyOrm2<<"name"<<"age"<<"hair";

  LazyOrm::LazyTransaction transaction;
  transaction.append(lazyOrm);
  transaction.append(lazyOrm2);

  return transaction.query_with_trim_consecutive_spaces(LazyOrm::LazyTransaction::MariaDB);
}

std::string transaction2() {

  LazyOrm::LazyOrm lazyOrm;
  lazyOrm[LazyOrm::UPDATE]="student";
  lazyOrm["name"]="anya";
  lazyOrm["age"]=6;
  lazyOrm["hair"]="pink";

  LazyOrm::LazyOrm lazyOrm2;
  lazyOrm2[LazyOrm::SELECT]="student";
  lazyOrm2<<"name"<<"age"<<"hair";

  LazyOrm::LazyTransaction transaction({lazyOrm,lazyOrm2});

  return transaction.query_with_trim_consecutive_spaces(LazyOrm::LazyTransaction::MariaDB);
}

TEST_CASE( "Factorials are computed", "[Lazy_Transaction]" ) {

  REQUIRE( Catch::trim(transaction1()) == R"(START TRANSACTION; UPDATE student SET `age`='6',`hair`='pink',`name`='anya' ; SELECT `age`,`hair`,`name` FROM student; COMMIT;)" );
  REQUIRE( Catch::trim(transaction2()) == R"(START TRANSACTION; UPDATE student SET `age`='6',`hair`='pink',`name`='anya' ; SELECT `age`,`hair`,`name` FROM student; COMMIT;)" );
}

TEST_CASE("LazyTransaction uses MariaDB SQL and preserves copied statements", "[transaction][regression][mariadb]")
{
    TransactionChecks::lazyDispatch<LazyOrm::TransactionMariadb>(
        LazyOrm::LazyTransaction::MariaDB, "START TRANSACTION;", "COMMIT;", "`");
}

TEST_CASE("LazyTransaction requires a supported explicit DBMS", "[transaction][regression][dispatch]")
{
    TransactionChecks::unsupportedDispatch();
}
