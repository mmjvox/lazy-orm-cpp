#include "LazyOrm.h"
#include "LazyTransaction.h"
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

template<class Operation, class Verify>
void checkAllocations(Operation operation, Verify verify)
{
    for (long failure = 0; failure < 256; ++failure) {
        bool threw = false;
        {
            AllocationFailure inject(failure);
            try { operation(); }
            catch (const std::bad_alloc &) { threw = true; }
        }
        CAPTURE(failure);
        verify(threw);
        if (!threw) return;
    }
    FAIL("operation never succeeded");
}

TEST_CASE("Builder assignment commits filters and properties together", "[phase5][exception]")
{
    orm::MariadbLazy destination("old", orm::SELECT);
    destination << "id";
    destination[orm::WHERE] = {{"old", 1}};
    const auto before = destination.queryString();
    orm::PostgreLazy source("new", orm::SELECT);
    source << "name";
    source[orm::WHERE] = {{"name", std::string(50, 'n')}};
    source[orm::Having::HAVING] = {{"age", 7}};
    source[orm::ORDERBY_DESC] = std::string(60, 'o');
    source[orm::GROUPBY] = std::string(70, 'g');
    source[orm::LIMIT] = 4;
    const auto after = orm::MariadbLazy(source).queryString();
    checkAllocations([&] { destination = source; }, [&](bool threw) {
        REQUIRE(destination.queryString() == (threw ? before : after));
    });
    auto &property = destination["name"];
    destination = destination;
    REQUIRE(&destination["name"] == &property);
}

TEST_CASE("Transaction and batch replacement cannot mix old and new entries", "[phase5][exception]")
{
    orm::LazyOrm old, next;
    old[orm::RAW_QUERY] = "SELECT 1;";
    next[orm::RAW_QUERY] = "SELECT 'replacement';";
    orm::LazyTransaction destination({old, old}), source({next, next});
    const auto dialect = orm::LazyTransaction::Postgres;
    const auto before = destination.queryString(dialect);
    const auto after = source.queryString(dialect);
    checkAllocations([&] { destination = source; }, [&](bool threw) {
        REQUIRE(destination.queryString(dialect) == (threw ? before : after));
    });
    orm::MariadbLazy batch("items", orm::BULK_INSERT);
    using Rows = std::list<std::map<orm::DbVariant, orm::DbVariant>>;
    const Rows initial{{{"id", 1}}, {{"id", 2}}}, replacement{{{"id", 3}}, {{"id", 4}}};
    batch.setProperties(initial);
    checkAllocations([&] { batch.setProperties(replacement); }, [&](bool threw) {
        REQUIRE(batch.batchProperties() == (threw ? initial : replacement));
    });
}

TEST_CASE("RAW_QUERY mutation and rendering never publish partial output", "[phase5][exception]")
{
    orm::MariadbLazy query("SELECT ?", orm::RAW_QUERY);
    const std::string key(80, 'k');
    query[key] = "old";
    const auto expected = "SELECT '" + key + "'";
    checkAllocations([&] { query << key; }, [&](bool threw) {
        REQUIRE(query.queryString() == (threw ? "SELECT 'old'" : expected));
    });
    std::string rendered;
    checkAllocations([&] { rendered = query.queryString(); }, [&](bool threw) {
        REQUIRE(rendered == (threw ? "" : expected));
    });
    checkAllocations([&] { query.setProperty(key, std::string(100, 'v')); }, [&](bool threw) {
        REQUIRE(query.buildParameterized().params.at(0).toString() == (threw ? key : std::string(100, 'v')));
    });
    query = orm::MariadbLazy("SELECT ?", orm::RAW_QUERY);
    checkAllocations([&] { query << key; }, [&](bool threw) {
        REQUIRE(query.properties().size() == (threw ? 0 : 1));
        REQUIRE(query.queryString() == (threw ? "" : expected));
    });
}

TEST_CASE("Failed row assignment and replacement preserve existing cells", "[phase5][exception]")
{
    orm::ResultRow row, source;
    row.insert("old", 3);
    source.insert("new", std::string(80, 'x'));
    checkAllocations([&] { row = source; }, [&](bool threw) {
        REQUIRE(row.toString() == (threw ? R"({"old":3})" : source.toString()));
    });
    const orm::DbVariant replacement = std::string(200, 'z');
    checkAllocations([&] { row.insert("new", replacement); }, [&](bool threw) {
        REQUIRE(row["new"].toString() == (threw ? std::string(80, 'x') : replacement.toString()));
    });
}

TEST_CASE("Numeric parsing propagates allocation failure without conversion", "[phase5][exception]")
{
    const std::string text = "1234567890123456";
    orm::DbVariant number = text;
    long long value = -1;
    checkAllocations([&] { value = number.toLongLong(); }, [&](bool threw) {
        REQUIRE(value == (threw ? -1 : 1234567890123456LL));
    });
    for (auto convert : {&orm::DbVariant::alterStringToNumber, &orm::DbVariant::alterStringToBestMatchType}) {
        number = text;
        checkAllocations([&] { (number.*convert)(); }, [&](bool threw) {
            REQUIRE(number.typeName() == (threw ? "string" : "float"));
            if (threw) REQUIRE(number.toString() == text);
        });
    }
}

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
