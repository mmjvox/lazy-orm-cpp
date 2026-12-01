#include "Result.h"
#include "ResultRow.h"
#include <catch2/catch_all.hpp>
#include <array>
#include <limits>
#include <memory>
#include <stdexcept>
#include <utility>

namespace orm = LazyOrm;

TEST_CASE("Result has deterministic initial metadata across vector constructors", "[phase5][result][state]")
{
    orm::Result empty;
    orm::Result sized(2);
    orm::Result filled(2, orm::ResultRow{});
    for (const auto *result : {&empty, &sized, &filled}) {
        REQUIRE(result->queryState() == orm::UndefinedQuery);
        REQUIRE(result->affectedRows() == 0);
        REQUIRE(result->insertId() == 0);
        REQUIRE_FALSE(result->hasError());
        REQUIRE(result->columnNames().empty());
    }
}

TEST_CASE("Result status and errors remain independent and explicitly replaceable", "[phase5][result][state]")
{
    orm::Result result;
    result.setQueryState(orm::QuerySuccess);
    result.setAffectedRows(4);
    result.setInsertId(42);
    result.setError("first");
    REQUIRE(result.hasError());
    REQUIRE(result.queryState() == orm::QuerySuccess);
    result.setQueryState(orm::QueryFailed);
    result.setError("second");
    REQUIRE(result.errorMessage() == "second");
    result.setError("");
    REQUIRE_FALSE(result.hasError());
    REQUIRE(result.queryState() == orm::QueryFailed);
    result = orm::Result{};
    REQUIRE(result.empty());
    REQUIRE(result.queryState() == orm::UndefinedQuery);
    REQUIRE(result.affectedRows() == 0);
    REQUIRE(result.insertId() == 0);
    result.setQueryState(orm::QuerySuccess);
    REQUIRE(result.empty());
    REQUIRE_FALSE(result.hasError());
}

TEST_CASE("ResultRow indexes stored column keys and replaces existing values", "[phase5][result][state]")
{
    orm::ResultRow row;
    row.insert("first", 11);
    row.insert("second", 22);
    row.insert("third", 33);
    REQUIRE(row.at(0).toLongLong() == 11);
    REQUIRE(row.at(1).toLongLong() == 22);
    REQUIRE(row["first"].toLongLong() == 11);
    row.insert("first", 99);
    REQUIRE(row.size() == 3);
    REQUIRE(row["first"].toLongLong() == 99);
    row.erase(1);
    REQUIRE(row.value("second", "missing").toString() == "missing");
    REQUIRE(row.at(1).typeName().empty());
    REQUIRE(row.at(2).toLongLong() == 33);
    REQUIRE(row.at(std::numeric_limits<unsigned long long>::max()).typeName().empty());
}

TEST_CASE("Result metadata applies through iteration serialization and value copies", "[phase5][result][lifetime]")
{
    orm::Result result;
    orm::ResultRow row;
    row.insert_or_assign(0, 7);
    result.push_back(row);
    result.setColumnNames(std::vector<std::string>{"id"});
    REQUIRE(result.begin()->value("id").toLongLong() == 7);
    REQUIRE(result.toString() == R"([{"id":7}])");
    REQUIRE(result.value(0)["id"].toLongLong() == 7);
    result.setColumnNames(std::vector<std::string>{"renamed"});
    REQUIRE(result.value(0)["renamed"].toLongLong() == 7);
    REQUIRE(result.begin()->value("renamed").toLongLong() == 7);
    REQUIRE(result.value(0)["id"].typeName().empty());
    const orm::Result copy = result;
    REQUIRE(copy.at(0)["renamed"].toLongLong() == 7);
    REQUIRE(copy[0]["renamed"].toLongLong() == 7);
    REQUIRE(copy.toIndentedString().find("renamed") != std::string::npos);
    result.setColumnNames(std::vector<std::string>{"different"});
    REQUIRE(copy[0]["renamed"].toLongLong() == 7);
    REQUIRE_THROWS_AS(result.at(2), std::out_of_range);
    REQUIRE(result.size() == 1);
    REQUIRE(result.value(2).empty());
    REQUIRE(result[0]["different"].toLongLong() == 7);
}

TEST_CASE("Result insertion overloads are available to consumers and retain row metadata", "[phase5][result][lifetime]")
{
    orm::ResultRow row;
    row.insert("id", 7);
    orm::Result standalone;
    standalone.push_back(orm::ResultRow(row));
    REQUIRE(standalone.toString() == R"([{"id":7}])");

    orm::Result result;
    result.setColumnNames(std::vector<std::string>{"id"});
    result.push_back(row);
    result.push_back(orm::ResultRow(row));
    result.insert(result.cend(), orm::ResultRow(row));
    result.insert(result.cend(), {row, row});
    const std::array<orm::ResultRow, 1> rows{row};
    result.insert(result.cend(), rows.begin(), rows.end());
    result.emplace_back(row);
    result.emplace(result.cbegin(), row);
    REQUIRE(result.size() == 8);
    for (const auto &stored : result) REQUIRE(stored["id"].toLongLong() == 7);
    result.assign(rows.begin(), rows.end());
    REQUIRE(result.size() == 1);
    REQUIRE(result[0]["id"].toLongLong() == 7);
    result.assign({row, row});
    REQUIRE(result.size() == 2);
    REQUIRE(result[1]["id"].toLongLong() == 7);
    result.assign(2, row);
    result.insert(result.cend(), 2, row);
    REQUIRE(result.size() == 4);
    for (const auto &stored : result) REQUIRE(stored["id"].toLongLong() == 7);
}

TEST_CASE("null metadata is rejected before modifying Result or ResultRow", "[phase5][result][error]")
{
    orm::Result result;
    result.setColumnNames(std::vector<std::string>{"id"});
    result.setQueryState(orm::QuerySuccess);
    REQUIRE_THROWS_AS(result.setColumnNames(std::shared_ptr<std::vector<std::string>>{}), std::invalid_argument);
    REQUIRE(result.columnName(0) == "id");
    REQUIRE(result.queryState() == orm::QuerySuccess);
    orm::ResultRow row;
    row.insert("id", 7);
    REQUIRE_THROWS_AS(row.setColumnNamesPtr(nullptr), std::invalid_argument);
    REQUIRE(row["id"].toLongLong() == 7);
    result.push_back(row);
    REQUIRE(result.value(0)["id"].toLongLong() == 7);
}

TEST_CASE("moved Result and ResultRow objects remain reusable after owner destruction", "[phase5][result][lifetime]")
{
    orm::Result source;
    source.setColumnNames(std::vector<std::string>{"id"});
    orm::ResultRow row;
    row.insert_or_assign(0, 7);
    source.push_back(row);
    source.setQueryState(orm::QuerySuccess);
    source.setAffectedRows(1);
    orm::Result destination(std::move(source));
    REQUIRE(destination[0]["id"].toLongLong() == 7);
    REQUIRE(destination.queryState() == orm::QuerySuccess);
    REQUIRE(source.queryState() == orm::UndefinedQuery);
    REQUIRE(source.affectedRows() == 0);
    REQUIRE(source.columnsSize() == 0);
    source.setColumnNames(std::vector<std::string>{"next"});
    source.push_back(row);
    REQUIRE(source[0]["next"].toLongLong() == 7);
    REQUIRE(destination[0]["id"].toLongLong() == 7);
    auto detached = destination.value(0);
    destination = orm::Result{};
    REQUIRE(detached["id"].toLongLong() == 7);
    orm::ResultRow moved(std::move(detached));
    REQUIRE(moved["id"].toLongLong() == 7);
    detached.insert("reused", 8);
    REQUIRE(detached["reused"].toLongLong() == 8);
    detached = std::move(moved);
    REQUIRE(detached["id"].toLongLong() == 7);
    moved.insert("again", 9);
    REQUIRE(moved["again"].toLongLong() == 9);
    detached = std::move(detached);
    REQUIRE(detached["id"].toLongLong() == 7);
    source = std::move(source);
    REQUIRE(source[0]["next"].toLongLong() == 7);
}
