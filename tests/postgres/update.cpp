#include <iostream>
#include "PostgreLazy.h"
#include "DbList.h"
#include <catch2/catch_all.hpp>
#include <cstdint>

std::string update1() {
  LazyOrm::PostgreLazy lazyOrm;
  lazyOrm[LazyOrm::UPDATE]="student";
  lazyOrm["name"]="anya";
  lazyOrm["age"]=6;
  lazyOrm["hair"]="pink";
  //
  lazyOrm[LazyOrm::WHERE] = {{"grade","in", LazyOrm::DbList({1,5,7,9})}};
  lazyOrm[LazyOrm::GROUPBY] = {{"group1","group2"}};
  lazyOrm[LazyOrm::ORDERBY] = {{"num1","num2"}};
  lazyOrm[LazyOrm::LIMIT] = "11,11";

  return lazyOrm.query_with_trim_consecutive_spaces();
}

TEST_CASE( "Factorials are computed", "[Lazy_UPDATE]" ) {
    // PostgreSQL UPDATE has no GROUP BY, HAVING, ORDER BY or LIMIT clause.
    REQUIRE(update1() == "");
}
