#include <iostream>
#include "DbList.h"
#include "JoinMariadb.h"
#include "MariadbLazy.h"

#include <catch2/catch_all.hpp>
#include <cstdint>

std::string join1() {

  LazyOrm::MariadbLazy student;
  student[LazyOrm::SELECT]="student";
  student.setProperties({"name","age","hair"});

  LazyOrm::MariadbLazy grade;
  grade[LazyOrm::SELECT]="grade";
  grade << "grade" << "passed";


  LazyOrm::JoinMariadb joinMariadb;
  joinMariadb[LazyOrm::Primary] = student;
  joinMariadb[LazyOrm::Joins] = {
    {LazyOrm::JoinRole::LeftJoin, grade, "student_id", "id"}
  };

  return joinMariadb.query_with_trim_consecutive_spaces();
}

// TODO: more tests

TEST_CASE( "Factorials are computed", "[Lazy_JOIN]" ) {
    REQUIRE( Catch::trim(join1()) ==
             "SELECT \n"
             "`student`.`age`, \n"
             "`student`.`hair`, \n"
             "`student`.`name`, \n"
             "`grade`.`grade`, \n"
             "`grade`.`passed` \n"
             "FROM `student` \n"
             "LEFT JOIN `grade` ON `student`.`id` = `grade`.`student_id` \n"
             ";" );
}

namespace {
class FilteredJoin : public LazyOrm::JoinMariadb {
public:
    void where(const LazyOrm::WhereFilter &filter) { mWhereFilter = filter; }
    void having(const LazyOrm::HavingFilter &filter) { mHavingFilter = filter; }
};

LazyOrm::LazyOrm table(const std::string &name, const std::vector<std::string> &columns)
{
    LazyOrm::LazyOrm query;
    query[LazyOrm::SELECT] = name;
    query.setProperties(columns);
    return query;
}
}

TEST_CASE("MariaDB JOIN preserves every SQL fragment byte", "[phase33][join][whitespace]")
{
    const std::vector<std::string> fragments{
        "content = 'hello    world'",
        R"(content = 'it\'s    fine')",
        "content = 'it''s    fine'",
        "content = \"double    quoted\"",
        "`two    words` = 1",
        "1 = 1 /* keep    block */ -- keep    line\n",
        "1 = 1 # keep    hash\n"
    };
    for (const auto &fragment : fragments) {
        CAPTURE(fragment);
        FilteredJoin join;
        join[LazyOrm::Primary] = table("messages", {"*"});
        join[LazyOrm::Joins] = {{LazyOrm::LeftJoin, table("users", {"id"}), "id", "user_id"}};
        join.where(LazyOrm::WhereFilter(fragment));
        const auto expected = "SELECT \n`messages`.*, \n`users`.`id` \nFROM `messages` \nLEFT JOIN `users` ON `messages`.`user_id` = `users`.`id` \n WHERE " + fragment + " ;";
        REQUIRE(join.queryString() == expected);
        REQUIRE(join.query_with_trim_consecutive_spaces() == expected);
    }
}

TEST_CASE("MariaDB LEFT RIGHT INNER and CROSS JOIN have exact syntax", "[phase33][join]")
{
    for (const auto &[role, keyword] : std::vector<std::pair<LazyOrm::JoinRole, std::string>>{
             {LazyOrm::LeftJoin, "LEFT"}, {LazyOrm::RightJoin, "RIGHT"}, {LazyOrm::InnerJoin, "INNER"}, {LazyOrm::CrossJoin, "CROSS"}}) {
        LazyOrm::JoinMariadb join;
        join[LazyOrm::Primary] = table("a", {"id"});
        join[LazyOrm::Joins] = {{role, table("b", {"value"}), "a_id", "id"}};
        const std::string condition = role == LazyOrm::CrossJoin ? "" : " ON `a`.`id` = `b`.`a_id`";
        REQUIRE(join.queryString() == "SELECT \n`a`.`id`, \n`b`.`value` \nFROM `a` \n" + keyword + " JOIN `b`" + condition + " \n;");
    }
}

TEST_CASE("MariaDB JOIN keeps multiple projections and joins in order", "[phase33][join]")
{
    LazyOrm::JoinMariadb join;
    join[LazyOrm::Primary] = table("a", {"*"});
    join[LazyOrm::Joins] = {
        {LazyOrm::LeftJoin, table("b", {}), "a_id", "id"},
        {LazyOrm::RightJoin, table("c", {"id"}), "a_id", "id"},
        {LazyOrm::InnerJoin, table("d", {"value"}), "a_id", "id"},
        {LazyOrm::CrossJoin, table("e", {"*"}), "", ""}
    };
    REQUIRE(join.queryString() ==
        "SELECT \n`a`.*, \n`c`.`id`, \n`d`.`value`, \n`e`.* \nFROM `a` \n"
        "LEFT JOIN `b` ON `a`.`id` = `b`.`a_id` \n"
        "RIGHT JOIN `c` ON `a`.`id` = `c`.`a_id` \n"
        "INNER JOIN `d` ON `a`.`id` = `d`.`a_id` \nCROSS JOIN `e` \n;");
}

TEST_CASE("MariaDB JOIN quotes table qualifiers and reserved identifiers", "[phase33][join]")
{
    LazyOrm::JoinMariadb join;
    join[LazyOrm::Primary] = table("app.order", {"select"});
    join[LazyOrm::Joins] = {{LazyOrm::LeftJoin, table("app.line items", {"order`key"}), "order`key", "id"}};
    REQUIRE(join.queryString() ==
        "SELECT \n`app`.`order`.`select`, \n`app`.`line items`.`order``key` \nFROM `app`.`order` \n"
        "LEFT JOIN `app`.`line items` ON `app`.`order`.`id` = `app`.`line items`.`order``key` \n;");
}

TEST_CASE("MariaDB JOIN rejects unsupported FULL JOIN and invalid configuration", "[phase33][join]")
{
    LazyOrm::JoinMariadb empty;
    REQUIRE(empty.queryString() == "");
    for (const auto role : {LazyOrm::FullJoin, static_cast<LazyOrm::JoinRole>(99)}) {
        LazyOrm::JoinMariadb join;
        join[LazyOrm::Primary] = table("a", {"id"});
        join[LazyOrm::Joins] = {{role, table("b", {"id"}), "a_id", "id"}};
        REQUIRE(join.queryString() == "");
        REQUIRE(join.query_with_trim_consecutive_spaces() == "");
    }
    for (const std::string name : {"", "a", "app."}) {
        LazyOrm::JoinMariadb join;
        join[LazyOrm::Primary] = table("a", {"id"});
        join[LazyOrm::Joins] = {{LazyOrm::LeftJoin, table(name, {"id"}), "a_id", "id"}};
        REQUIRE(join.queryString() == "");
    }
    LazyOrm::JoinMariadb missingCondition;
    missingCondition[LazyOrm::Primary] = table("a", {"id"});
    missingCondition[LazyOrm::Joins] = {{LazyOrm::InnerJoin, table("b", {"id"}), "", "id"}};
    REQUIRE(missingCondition.queryString() == "");
    LazyOrm::JoinMariadb noProjection;
    noProjection[LazyOrm::Primary] = table("a", {});
    noProjection[LazyOrm::Joins] = {{LazyOrm::InnerJoin, table("b", {}), "a_id", "id"}};
    REQUIRE(noProjection.queryString() == "");
}
