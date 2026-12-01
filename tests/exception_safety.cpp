#include "LazyOrm.h"
#include "Result.h"
#include <catch2/catch_all.hpp>
#include <cstdlib>
#include <new>

// This executable alone injects allocation failures. The counter is enabled
// only around library operations; Catch2 assertions run after it is disabled.
namespace {
thread_local long allocationsRemaining = -1;
struct AllocationFailure {
    explicit AllocationFailure(long count) { allocationsRemaining = count; }
    ~AllocationFailure() { allocationsRemaining = -1; }
};
}

void *operator new(std::size_t size)
{
    if (allocationsRemaining == 0) throw std::bad_alloc{};
    if (allocationsRemaining > 0) --allocationsRemaining;
    if (auto *memory = std::malloc(size == 0 ? 1 : size)) return memory;
    throw std::bad_alloc{};
}
void *operator new[](std::size_t size) { return ::operator new(size); }
void operator delete(void *memory) noexcept { std::free(memory); }
void operator delete[](void *memory) noexcept { std::free(memory); }
void operator delete(void *memory, std::size_t) noexcept { std::free(memory); }
void operator delete[](void *memory, std::size_t) noexcept { std::free(memory); }

namespace orm = LazyOrm;

TEST_CASE("Result copy assignment does not publish partial rows or metadata on allocation failure",
          "[phase5][exception][result]")
{
    orm::Result source;
    source.setColumnNames(std::vector<std::string>{"new_column"});
    source.setQueryState(orm::QuerySuccess);
    source.setAffectedRows(3);
    source.setInsertId(99);
    orm::ResultRow row;
    row.insert_or_assign(0, std::string(200, 'n'));
    source.assign(3, row);
    bool completed = false;
    for (long failure = 0; failure < 128 && !completed; ++failure) {
        orm::Result destination;
        destination.setColumnNames(std::vector<std::string>{"old_column"});
        row.insert_or_assign(0, std::string(200, 'o'));
        destination.assign(3, row);
        destination.setQueryState(orm::QueryFailed);
        destination.setError(std::string(100, 'e'));
        const auto before = destination.toString();
        bool threw = false;
        {
            AllocationFailure inject(failure);
            try { destination = source; }
            catch (const std::bad_alloc &) { threw = true; }
        }
        CAPTURE(failure);
        if (threw) {
            REQUIRE(destination.toString() == before);
            REQUIRE(destination.queryState() == orm::QueryFailed);
            REQUIRE(destination.errorMessage() == std::string(100, 'e'));
            REQUIRE(destination.columnName(0) == "old_column");
            destination = source;
        } else {
            completed = true;
        }
        REQUIRE(destination.toString() == source.toString());
        REQUIRE(destination.queryState() == orm::QuerySuccess);
        REQUIRE_FALSE(destination.hasError());
    }
    REQUIRE(completed);
}

TEST_CASE("ResultRow failed insertion leaves shared column names and values unchanged", "[phase5][exception][result]")
{
    bool completed = false;
    for (long failure = 0; failure < 32 && !completed; ++failure) {
        auto names = std::make_shared<std::vector<std::string>>(std::initializer_list<std::string>{"id"});
        orm::ResultRow row;
        row.setColumnNamesPtr(names);
        row.insert("id", 7);
        const std::string name(100, 'c');
        const orm::DbVariant value = std::string(100, 'v');
        bool threw = false;
        {
            AllocationFailure inject(failure);
            try { row.insert(name, value); }
            catch (const std::bad_alloc &) { threw = true; }
        }
        CAPTURE(failure);
        if (threw) {
            REQUIRE(names->size() == 1);
            REQUIRE(row.size() == 1);
            REQUIRE(row["id"].toLongLong() == 7);
            REQUIRE(row[name].typeName().empty());
            row.insert(name, value);
        } else {
            completed = true;
        }
        REQUIRE(names->size() == 2);
        REQUIRE(row[name].toString() == value.toString());
    }
    REQUIRE(completed);
}

TEST_CASE("failed SQL allocation leaves query inputs available for subsequent generation", "[phase5][exception][state]")
{
    for (const auto dbms : {orm::LazyOrm::MariaDB, orm::LazyOrm::Postgres, orm::LazyOrm::Sqlite3}) {
        orm::LazyOrm query;
        query[orm::SELECT] = "items";
        query << "id";
        query[orm::WHERE] = {{"name", std::string(100, 'x')}};
        const auto expected = query.queryString(dbms);
        const auto bound = query.buildParameterized(dbms);
        for (const bool parameterized : {false, true}) {
            bool threw = false;
            {
                AllocationFailure inject(0);
                try {
                    if (parameterized) query.buildParameterized(dbms);
                    else query.queryString(dbms);
                } catch (const std::bad_alloc &) { threw = true; }
            }
            REQUIRE(threw);
            REQUIRE(query.queryString(dbms) == expected);
            REQUIRE(query.buildParameterized(dbms).sql == bound.sql);
            REQUIRE(query.buildParameterized(dbms).params[0].toString() == std::string(100, 'x'));
        }
    }
}
