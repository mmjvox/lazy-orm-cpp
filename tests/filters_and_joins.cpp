#include "query_builder_checks.h"
#include "FilteringLazy.h"
#include "JoinMariadb.h"
#include "LazyOrm.h"
#include "MariadbFilteringLazy.h"
#include "MariadbLazy.h"
#include "PostgreFilteringLazy.h"
#include "PostgreLazy.h"
#include "SqliteFilteringLazy.h"
#include "SqliteLazy.h"
#include <catch2/catch_all.hpp>
#include <string>
#include <vector>

namespace orm = LazyOrm;
using QueryBuilderChecks::dialectSql;
using Value = orm::DbVariant;

TEST_CASE("FilteringAbstractLazy reservation, direction toggles, appendFilter, and invalid-item rejection",
          "[regression][filter][api]")
{
    // reservedFilter lifecycle and batch setFilterForReserved.
    {
        orm::MariadbFilteringLazy flt;
        REQUIRE(flt.reservedFilter() == orm::None);
        auto &ref = flt[orm::ORDERBY_DESC];
        REQUIRE(&ref == &flt);
        REQUIRE(flt.reservedFilter() == orm::ORDERBY_DESC);
        ref = "id";
        REQUIRE(flt.reservedFilter() == orm::None);
        REQUIRE(flt.orderByString() == " ORDER BY `id` DESC ");

        flt.setFilterForReserved({
            {orm::GROUPBY, std::vector<Value>{"team", "role"}},
            {orm::ORDERBY_ASC, "name"},
            {orm::LIMIT, std::vector<Value>{10, 5}},
        });
        REQUIRE(flt.reservedFilter() == orm::None);
        REQUIRE(flt.filter_conditions_with_trim_consecutive_spaces() ==
                " GROUP BY `team`,`role` ORDER BY `name` ASC LIMIT 10 OFFSET 5 ");
    }

    // setASC / setDESC state transitions.
    {
        orm::PostgreFilteringLazy flt;
        flt.setFilter(orm::ORDERBY, "id");
        REQUIRE(flt.orderbyString() == R"( ORDER BY "id" )");
        flt.setASC(true);
        REQUIRE(flt.orderbyString() == R"( ORDER BY "id" ASC )");
        flt.setDESC(false); // Must not clear ASC when DESC is not active.
        REQUIRE(flt.orderbyString() == R"( ORDER BY "id" ASC )");
        flt.setASC(false);
        REQUIRE(flt.orderbyString() == R"( ORDER BY "id" )");
        flt.setDESC(true);
        REQUIRE(flt.orderbyString() == R"( ORDER BY "id" DESC )");
        flt.setASC(false); // Must not clear DESC when ASC is not active.
        REQUIRE(flt.orderbyString() == R"( ORDER BY "id" DESC )");
        flt.setDESC(false);
        REQUIRE(flt.orderbyString() == R"( ORDER BY "id" )");
    }

    // Named setFilter handles empty, unknown, and mixed-case filter names; None is a no-op.
    {
        orm::SqliteFilteringLazy flt;
        flt.setFilter({});
        flt.setFilter({"unknown_filter", "id"});
        REQUIRE(flt.filter_conditions_with_trim_consecutive_spaces().empty());

        flt.setFilter({"GroupBy", "team"});
        flt.setFilter({"OrderBy_Desc", "score"});
        flt.setFilter({"LiMiT", 7, 2});
        REQUIRE(flt.filter_conditions_with_trim_consecutive_spaces() ==
                " GROUP BY `team` ORDER BY `score` DESC LIMIT 7 OFFSET 2 ");

        flt.setFilter(orm::None, "ignored");
        flt.setFilter(orm::None, {orm::FilterVariant("ignored")});
        Value extra = "ignored";
        flt.appendFilter(orm::None, extra);
        REQUIRE(flt.filter_conditions_with_trim_consecutive_spaces() ==
                " GROUP BY `team` ORDER BY `score` DESC LIMIT 7 OFFSET 2 ");

        // appendFilter preserves non-ORDERBY direction when appending with ORDERBY.
        Value second = "id";
        flt.appendFilter(orm::ORDERBY, second);
        REQUIRE(flt.orderbyString() == " ORDER BY `score` DESC,`id` DESC ");
        Value third = "name";
        flt.appendFilter(orm::ORDERBY_ASC, third);
        REQUIRE(flt.orderbyString() == " ORDER BY `score` ASC,`id` ASC,`name` ASC ");
    }

    // Query-level appendFilter across concrete dialects (LazyOrm::appendFilter is protected).
    {
        orm::MariadbLazy ma("items", orm::SELECT);
        orm::PostgreLazy pg("items", orm::SELECT);
        orm::SqliteLazy sq("items", orm::SELECT);
        ma << "id"; pg << "id"; sq << "id";

        ma.appendFilter(orm::ORDERBY_DESC, "id");
        pg.appendFilter(orm::ORDERBY_DESC, "id");
        sq.appendFilter(orm::ORDERBY_DESC, "id");

        ma.appendFilter(orm::LIMIT, 4);
        pg.appendFilter(orm::LIMIT, 4);
        sq.appendFilter(orm::LIMIT, 4);

        REQUIRE(ma.queryString() == "SELECT `id` FROM items ORDER BY `id` DESC LIMIT 4 ;");
        REQUIRE(pg.queryString() == R"(SELECT "id" FROM items ORDER BY "id" DESC LIMIT 4 ;)");
        REQUIRE(sq.queryString() == "SELECT `id` FROM items ORDER BY `id` DESC LIMIT 4 ;");
    }

    // Partial invalid entries in ORDER BY or GROUP BY reject the entire clause/query
    // rather than silently dropping the bad item.
    const std::vector<std::vector<Value>> badOrderEntries{
        {"valid", "[DESC]"},
        {"valid", "[ASC]"},
        {"valid", "[func]   "},
        {"valid", true},
        {"valid", orm::BlobType{}},
        {"valid", std::string("bad\0col", 7)},
    };
    for (const auto &badOrder : badOrderEntries) {
        for (const auto dbms : {orm::LazyOrm::MariaDB, orm::LazyOrm::Postgres, orm::LazyOrm::Sqlite3}) {
            orm::LazyOrm q;
            q[orm::SELECT] = "items";
            q << "id";
            q[orm::ORDERBY] = orm::FilterVariant(badOrder);
            REQUIRE(q.queryString(dbms).empty());
            REQUIRE(q.buildParameterized(dbms).sql.empty());
        }
    }
    const std::vector<std::vector<Value>> badGroupEntries{
        {"valid", "[func]   "},
        {"valid", "[no']   "},
        {"valid", true},
        {"valid", orm::BlobType{}},
        {"valid", std::string("bad\0col", 7)},
    };
    for (const auto &badGroup : badGroupEntries) {
        for (const auto dbms : {orm::LazyOrm::MariaDB, orm::LazyOrm::Postgres, orm::LazyOrm::Sqlite3}) {
            orm::LazyOrm q;
            q[orm::SELECT] = "items";
            q << "id";
            q[orm::GROUPBY] = orm::FilterVariant(badGroup);
            REQUIRE(q.queryString(dbms).empty());
            REQUIRE(q.buildParameterized(dbms).sql.empty());
        }
    }

    // Generic FilteringLazy always renders empty clause strings until converted.
    {
        orm::FilteringLazy generic;
        generic.setFilter(orm::GROUPBY, "team");
        generic.setFilter(orm::ORDERBY_DESC, "id");
        generic.setFilter(orm::LIMIT, 5);
        REQUIRE(generic.groupString().empty());
        REQUIRE(generic.orderbyString().empty());
        REQUIRE(generic.limitString().empty());
        REQUIRE(generic.filter_conditions_with_trim_consecutive_spaces().empty());

        orm::PostgreFilteringLazy pg(generic);
        REQUIRE(pg.filter_conditions_with_trim_consecutive_spaces() ==
                R"( GROUP BY "team" ORDER BY "id" DESC LIMIT 5 )");
    }
}

TEST_CASE("FilterVariant handles whitespace-only values and scalar/monostate append transitions",
          "[regression][filtervariant]")
{
    orm::FilterVariant emptyStr(Value(""));
    REQUIRE(emptyStr.empty());
    REQUIRE(emptyStr.toDbVariants().empty());

    orm::FilterVariant wsScalar(Value(" \t\r\n"));
    REQUIRE(wsScalar.empty());
    REQUIRE(wsScalar.toDbVariants().empty());

    orm::FilterVariant wsVec(std::vector<Value>{" ", "\t"});
    REQUIRE(wsVec.empty());

    Value seven = 7;
    emptyStr.append(seven);
    REQUIRE(emptyStr.toDbVariants().size() == 1);
    REQUIRE(emptyStr.toDbVariants()[0].toLongLong() == 7);

    orm::FilterVariant nonEmptyScalar(Value(3));
    nonEmptyScalar.append(seven);
    REQUIRE(nonEmptyScalar.toDbVariants().size() == 2);
    REQUIRE(nonEmptyScalar.toDbVariants()[0].toLongLong() == 3);
    REQUIRE(nonEmptyScalar.toDbVariants()[1].toLongLong() == 7);
}

namespace {
class FullFeaturedJoin : public orm::JoinMariadb {
public:
    void setWhere(const orm::WhereFilter &w) { mWhereFilter = w; }
    void setHaving(const orm::HavingFilter &h) { mHavingFilter = h; }
};

orm::LazyOrm joinTable(const std::string &name, const std::vector<std::string> &cols)
{
    orm::LazyOrm q;
    q[orm::SELECT] = name;
    q.setProperties(cols);
    return q;
}
} // namespace

TEST_CASE("JoinMariadb handles self-join rejection, qualified columns, markers, aliases, clauses, and copy construction",
          "[regression][join][mariadb]")
{
    // Duplicate/self-join table names are rejected because the API has no table aliases.
    {
        orm::JoinMariadb selfJoin;
        selfJoin[orm::Primary] = joinTable("users", {"id"});
        selfJoin[orm::Joins] = {{orm::LeftJoin, joinTable("users", {"name"}), "manager_id", "id"}};
        REQUIRE(selfJoin.queryString().empty());

        orm::JoinMariadb dupJoined;
        dupJoined[orm::Primary] = joinTable("users", {"id"});
        dupJoined[orm::Joins] = {
            {orm::LeftJoin, joinTable("orders", {"id"}), "user_id", "id"},
            {orm::InnerJoin, joinTable("orders", {"total"}), "user_id", "id"},
        };
        REQUIRE(dupJoined.queryString().empty());
    }

    // Already-qualified projection columns, qualified join columns, [func]/[no'], and '->' aliases.
    {
        orm::JoinMariadb join;
        join[orm::Primary] = joinTable("users", {"users.id", "name -> user_name", "[func]COUNT(*)"});
        join[orm::Joins] = {{orm::InnerJoin, joinTable("orders", {"orders.total", "[no']1"}),
                             "orders.user_id", "users.id"}};
        REQUIRE(join.queryString() ==
                "SELECT \n"
                "COUNT(*), \n"
                "`users`.`name` as 'user_name', \n"
                "`users`.`id`, \n"
                "1, \n"
                "`orders`.`total` \n"
                "FROM `users` \n"
                "INNER JOIN `orders` ON `users`.`id` = `orders`.`user_id` \n"
                ";");
    }

    // Clause ordering (WHERE and HAVING via protected JoinAbstract filters) and invalid clause rejection.
    {
        FullFeaturedJoin join;
        join[orm::Primary] = joinTable("users", {"id"});
        join[orm::Joins] = {{orm::LeftJoin, joinTable("orders", {"total"}), "user_id", "id"}};
        join.setWhere(orm::WhereFilter{{"users.active", true}});
        join.setHaving(orm::HavingFilter{{"[func]COUNT(*)", ">", 1}});

        REQUIRE(join.queryString() ==
                "SELECT \n`users`.`id`, \n`orders`.`total` \n"
                "FROM `users` \n"
                "LEFT JOIN `orders` ON `users`.`id` = `orders`.`user_id` \n"
                " WHERE (`users.active` = true) HAVING (COUNT(*) > '1') ;");

        // Copy construction preserves independent filter and join state.
        FullFeaturedJoin copy(join);
        REQUIRE(copy.queryString() == join.queryString());
        copy[orm::Joins].clear();
        REQUIRE(copy.queryString() != join.queryString());

        // Invalid WHERE or HAVING (including logical-only HAVING) fails the whole join render.
        FullFeaturedJoin logicalOnlyHaving;
        logicalOnlyHaving[orm::Primary] = joinTable("users", {"id"});
        logicalOnlyHaving[orm::Joins] = {{orm::LeftJoin, joinTable("orders", {"total"}), "user_id", "id"}};
        logicalOnlyHaving.setHaving(orm::HavingFilter(std::string("AND")));
        REQUIRE(logicalOnlyHaving.queryString().empty());

        FullFeaturedJoin badHaving(join);
        badHaving.setHaving(orm::HavingFilter(std::vector<Value>{"id", "= 1 OR 1=1", 1}));
        REQUIRE(badHaving.queryString().empty());

        FullFeaturedJoin badWhere(join);
        badWhere.setWhere(orm::WhereFilter(std::vector<Value>{"id", "= 1 OR 1=1", 1}));
        REQUIRE(badWhere.queryString().empty());
    }
}
