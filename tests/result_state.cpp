#include "Result.h"
#include "ResultRow.h"
#include <catch2/catch_all.hpp>
#include <array>
#include <limits>
#include <memory>
#include <stdexcept>
#include <utility>

namespace orm = LazyOrm;

TEST_CASE("Result serialization distinguishes missing SQL values from text", "[phase5][result]")
{
    orm::ResultRow row;
    row.insert("v", std::monostate{});
    REQUIRE(row.toString() == R"({"v":null})");
    REQUIRE(row.toIndentedString() == "\n  {\n   \"v\":null\n  }");
    row.insert("v", "NULL");
    REQUIRE(row.toString() == R"({"v":"NULL"})");
    orm::Result result;
    result.setQueryState(static_cast<orm::QueryState>(99));
    REQUIRE(static_cast<unsigned>(result.queryState()) == 99);
    REQUIRE_FALSE(result.hasError());
}

TEST_CASE("Result allocator range and list constructors initialize metadata", "[phase5][result]")
{
    orm::ResultRow row;
    row.insert("key", 3);
    std::array rows{row};
    orm::Result::allocator_type allocator;
    orm::Result empty(allocator), sized(1, allocator), filled(1, row, allocator);
    orm::Result range(rows.begin(), rows.end(), allocator), list({row}, allocator);
    orm::Result fromVector(std::vector<orm::ResultRow>{row}, allocator);
    for (const auto *value : {&empty, &sized, &filled, &range, &list, &fromVector}) {
        REQUIRE(value->queryState() == orm::UndefinedQuery);
        REQUIRE(value->affectedRows() == 0);
        REQUIRE(value->insertId() == 0);
        REQUIRE(value->columnNames().empty());
        REQUIRE(value->errorMessage().empty());
    }
    for (const auto *value : {&filled, &range, &list, &fromVector}) {
        REQUIRE(value->front()["key"].toLongLong() == 3);
    }
}

TEST_CASE("Result copy move swap and clear preserve complete state", "[phase5][result]")
{
    orm::Result original;
    original.setColumnNames(std::vector<std::string>{"key"});
    original.emplace_back().insert("key", 8);
    original.setQueryState(orm::QueryExecuting);
    original.setError("message");
    original.setInsertId(42);
    original.setAffectedRows(2);
    const auto check = [](const orm::Result &result) {
        REQUIRE(result.queryState() == orm::QueryExecuting);
        REQUIRE(result.errorMessage() == "message");
        REQUIRE(result.insertId() == 42);
        REQUIRE(result.affectedRows() == 2);
        REQUIRE(result.columnName(0) == "key");
    };
    original = original;
    orm::Result copy(original), assigned;
    assigned = original;
    check(copy);
    check(assigned);
    copy.front().insert("key", 10);
    REQUIRE(original.front()["key"].toLongLong() == 8);
    assigned = std::move(copy);
    check(assigned);
    REQUIRE(copy.empty());
    REQUIRE(copy.queryState() == orm::UndefinedQuery);
    REQUIRE_FALSE(copy.hasError());
    REQUIRE(copy.insertId() == 0);
    REQUIRE(copy.affectedRows() == 0);
    REQUIRE(copy.columnsSize() == 0);
    assigned.swap(copy);
    check(copy);
    REQUIRE(copy.front()["key"].toLongLong() == 10);
    copy.clear();
    REQUIRE(copy.empty());
    check(copy);
}

TEST_CASE("Result resize attaches shared names and const reads preserve explicit row overrides", "[phase5][result]")
{
    auto names = std::make_shared<std::vector<std::string>>();
    orm::ResultRow detached;
    {
        orm::Result result;
        result.setColumnNames(names);
        result.resize(1);
        result.front().insert_or_assign(0, 4);
        result.resize(2, result.front());
        result.emplace_back().insert_or_assign(0, 4);
        names->push_back("id");
        for (const auto &row : result) REQUIRE(row["id"].toLongLong() == 4);
        detached = result.back();
        orm::ResultRow replacement;
        replacement.insert("local", 9);
        result.front().swap(replacement);
        const auto &view = std::as_const(result);
        REQUIRE(view.at(0)["local"].toLongLong() == 9);
        REQUIRE(view[0]["local"].toLongLong() == 9);
        REQUIRE(view.toString() == R"([{"local":9},{"id":4},{"id":4}])");
        REQUIRE(view.toIndentedString().find("local") != std::string::npos);
        REQUIRE(replacement["id"].toLongLong() == 4);
    }
    names->front() = "renamed";
    names.reset();
    REQUIRE(detached["renamed"].toLongLong() == 4);
    detached = detached;
    auto other = detached;
    other.insert("new", 5);
    REQUIRE(detached.value("new", 13).toLongLong() == 13);
    detached.insert("new", 6);
    REQUIRE(detached.at(1).toLongLong() == 6);
    REQUIRE(other.at(1).toLongLong() == 5);
}

TEST_CASE("ResultRow named insertion cannot erase an unnamed cell", "[phase5][result]")
{
    orm::ResultRow row;
    row.insert_or_assign(0, 17);
    REQUIRE_THROWS_AS(row.insert("new", 1), std::invalid_argument);
    REQUIRE(row.at(0).toLongLong() == 17);
    REQUIRE(row["new"].typeName().empty());
    REQUIRE_THROWS_AS(row.toString(), std::out_of_range);
}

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
