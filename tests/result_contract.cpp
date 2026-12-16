#include "Result.h"
#include "ResultRow.h"
#include <catch2/catch_all.hpp>
#include <limits>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

namespace orm = LazyOrm;

TEST_CASE("Result empty serialization, QueryState::NoResultQuery, and out-of-bounds schema access",
          "[phase10_2][result][state]")
{
    orm::Result empty;
    REQUIRE(empty.empty());
    REQUIRE(empty.size() == 0);
    REQUIRE(empty.toString() == "[]");
    REQUIRE(empty.toIndentedString() == "[]");
    REQUIRE(empty.columnsSize() == 0);
    REQUIRE(empty.columnNames().empty());
    REQUIRE(empty.columnName(0).empty());
    REQUIRE(empty.columnName(99).empty());
    REQUIRE(empty.queryState() == orm::UndefinedQuery);
    REQUIRE_FALSE(empty.hasError());

    empty.setQueryState(orm::NoResultQuery);
    REQUIRE(empty.queryState() == orm::NoResultQuery);
    REQUIRE_FALSE(empty.hasError());

    // Large affectedRows and insertId values round-trip faithfully.
    const auto maxSize = std::numeric_limits<std::size_t>::max();
    const auto maxUll = std::numeric_limits<unsigned long long>::max();
    empty.setAffectedRows(maxSize);
    empty.setInsertId(maxUll);
    REQUIRE(empty.affectedRows() == maxSize);
    REQUIRE(empty.insertId() == maxUll);

    // QueryFailed with empty errorMessage has hasError() == false (independent state vs message).
    empty.setQueryState(orm::QueryFailed);
    REQUIRE_FALSE(empty.hasError());
    empty.setError("boom");
    REQUIRE(empty.hasError());
    REQUIRE(empty.errorMessage() == "boom");

    // Out-of-bounds columnName() on populated schema returns empty string.
    empty.setColumnNames(std::vector<std::string>{"id", "name"});
    REQUIRE(empty.columnsSize() == 2);
    REQUIRE(empty.columnName(0) == "id");
    REQUIRE(empty.columnName(1) == "name");
    REQUIRE(empty.columnName(2).empty());
}

TEST_CASE("Result distinguishes schema-attached from schema-less row ownership and handles clear vs swap",
          "[phase10_2][result][schema]")
{
    // Schema-less Result keeps each standalone ResultRow's own column schema intact.
    {
        orm::Result schemaless;
        orm::ResultRow first, second;
        first.insert("a", 1);
        second.insert("b", 2);
        schemaless.push_back(first);
        schemaless.push_back(second);

        REQUIRE(schemaless.columnsSize() == 0);
        REQUIRE(schemaless[0]["a"].toLongLong() == 1);
        REQUIRE(schemaless[1]["b"].toLongLong() == 2);
        REQUIRE(schemaless[0]["b"].typeName().empty());
        REQUIRE(schemaless[1]["a"].typeName().empty());

        // Setting schema later attaches the shared schema to all existing and future rows.
        schemaless.setColumnNames(std::vector<std::string>{"col0"});
        REQUIRE(schemaless.columnsSize() == 1);
        REQUIRE(schemaless[0]["col0"].toLongLong() == 1);
        REQUIRE(schemaless[1]["col0"].toLongLong() == 2);

        // Mutating a schema-attached row extends the shared column-names vector.
        schemaless[0].insert("col1", "added");
        REQUIRE(schemaless.columnsSize() == 2);
        REQUIRE(schemaless.columnName(1) == "col1");
        REQUIRE(schemaless[0]["col1"].toString() == "added");
        REQUIRE(schemaless[1]["col1"].typeName().empty());

        // Out-of-bounds Result::value() returns an empty ResultRow without resizing Result,
        // attached to Result's shared schema.
        const auto sizeBefore = schemaless.size();
        auto missing = schemaless.value(99);
        REQUIRE(schemaless.size() == sizeBefore);
        REQUIRE(missing.empty());
        missing.insert("col2", 42);
        REQUIRE(schemaless.columnsSize() == 3);
        REQUIRE(schemaless.columnName(2) == "col2");
    }

    // Result::clear() removes rows while retaining metadata and schema.
    {
        orm::Result res;
        res.setQueryState(orm::QuerySuccess);
        res.setAffectedRows(5);
        res.setInsertId(12);
        res.setError("warn");
        res.setColumnNames(std::vector<std::string>{"id"});
        res.emplace_back().insert("id", 1);

        res.clear();
        REQUIRE(res.empty());
        REQUIRE(res.queryState() == orm::QuerySuccess);
        REQUIRE(res.affectedRows() == 5);
        REQUIRE(res.insertId() == 12);
        REQUIRE(res.errorMessage() == "warn");
        REQUIRE(res.columnsSize() == 1);
        REQUIRE(res.columnName(0) == "id");

        // Zero-count resize and assign clear rows while keeping metadata.
        res.emplace_back().insert("id", 7);
        REQUIRE(res.size() == 1);
        res.resize(0);
        REQUIRE(res.empty());
        res.emplace_back().insert("id", 8);
        res.assign(0, orm::ResultRow{});
        REQUIRE(res.empty());
        REQUIRE(res.columnsSize() == 1);
    }

    // Mutable Result::at() / operator[] allow in-place row replacement; Result::swap exchanges metadata.
    {
        orm::Result a, b;
        a.setQueryState(orm::QuerySuccess);
        a.setAffectedRows(1);
        a.setColumnNames(std::vector<std::string>{"id"});
        a.resize(1);
        a.at(0).insert("id", 10);

        b.setQueryState(orm::QueryFailed);
        b.setError("err");
        b.setColumnNames(std::vector<std::string>{"name"});
        b.resize(1);
        b[0].insert("name", "Lee");

        a.swap(b);
        REQUIRE(a.queryState() == orm::QueryFailed);
        REQUIRE(a.errorMessage() == "err");
        REQUIRE(a.at(0)["name"].toString() == "Lee");
        REQUIRE(b.queryState() == orm::QuerySuccess);
        REQUIRE(b.affectedRows() == 1);
        REQUIRE(b[0]["id"].toLongLong() == 10);
    }
}

TEST_CASE("ResultRow handles 32-bit index bounds, sparse fields, empty serialization, and swap",
          "[phase10_2][result][row]")
{
    orm::ResultRow empty;
    REQUIRE(empty.empty());
    REQUIRE(empty.toString() == "{}");
    REQUIRE(empty.toIndentedString() == "\n  {\n  }");

    // unsigned long long index > UINT_MAX must not wrap around to index 0.
    empty.insert("id", 77);
    const unsigned long long beyondUintMax =
        static_cast<unsigned long long>(std::numeric_limits<unsigned int>::max()) + 1ULL;
    REQUIRE(empty.at(0).toLongLong() == 77);
    REQUIRE(empty.at(beyondUintMax).typeName().empty());
    REQUIRE(empty.value(beyondUintMax).typeName().empty());

    // Sparse schema: column exists in shared schema without a cell in this row.
    auto schema = std::make_shared<std::vector<std::string>>(
        std::vector<std::string>{"id", "opt", "flag", "score"});
    orm::ResultRow row;
    row.setColumnNamesPtr(schema);
    row.insert("id", 5);
    row.insert("flag", false);
    row.insert("score", 2.5);
    REQUIRE(row["opt"].typeName().empty());
    REQUIRE(row.value("opt", "default_opt").toString() == "default_opt");
    REQUIRE(row.at(1).typeName().empty());
    REQUIRE(row.value(1ULL).typeName().empty());
    REQUIRE_FALSE(row["flag"].toBool());
    REQUIRE(row["score"].toLongDouble() == 2.5L);

    // Replacing existing named column does not grow shared schema.
    row.insert("id", 9);
    REQUIRE(schema->size() == 4);
    REQUIRE(row["id"].toLongLong() == 9);

    // ResultRow::swap exchanges both cell storage and shared column-names pointer.
    orm::ResultRow other;
    other.insert("only", "x");
    row.swap(other);
    REQUIRE(row.size() == 1);
    REQUIRE(row["only"].toString() == "x");
    REQUIRE(row["id"].typeName().empty());
    REQUIRE(other["id"].toLongLong() == 9);
    REQUIRE(other["only"].typeName().empty());
}
