#include "../query_builder_checks.h"
#include <type_traits>

namespace orm = LazyOrm;
using QueryBuilderChecks::dialectSql;

TEMPLATE_TEST_CASE("Bulk UPDATE rejects HAVING rather than dropping a restriction",
                   "[phase41][having][bulk_update][parameterized]",
                   orm::MariadbLazy, orm::PostgreLazy, orm::SqliteLazy)
{
    TestType query;
    query[orm::BULK_UPDATE] = "items";
    query.setPrimaryKey("id");
    query.setProperties(std::list<std::map<orm::DbVariant, orm::DbVariant>>{
        {{"id", 1}, {"value", "new"}}});
    query[orm::WHERE] = {{"id", 1}};
    const auto before = query.queryString();
    const auto parameters = query.buildParameterized();
    REQUIRE_FALSE(before.empty());
    REQUIRE_FALSE(parameters.sql.empty());
    query.setNestedHaving(orm::HavingFilter{{"id", 99}});
    REQUIRE(query.queryString().empty());
    REQUIRE(query.buildParameterized().sql.empty());
    REQUIRE(query.buildParameterized().params.empty());
    query[orm::Having::HAVING].setWhereFilterVector({});
    REQUIRE(query.queryString() == before);
    const auto reused = query.buildParameterized();
    REQUIRE(reused.sql == parameters.sql);
    REQUIRE(reused.params.size() == parameters.params.size());
    for (size_t i = 0; i < parameters.params.size(); ++i) {
        REQUIRE(reused.params[i].typeName() == parameters.params[i].typeName());
        REQUIRE(reused.params[i].toString() == parameters.params[i].toString());
    }
}

TEST_CASE("FilterVariant retains both scalar and vector alternatives", "[phase33][filtervariant]")
{
    orm::FilterVariant empty;
    REQUIRE(empty.empty());
    REQUIRE(empty.toDbVariants().empty());
    orm::FilterVariant scalar = orm::DbVariant(7);
    REQUIRE_FALSE(scalar.empty());
    REQUIRE(scalar.toDbVariants().size() == 1);
    REQUIRE(scalar.toDbVariants()[0].typeName() == "int");
    REQUIRE(scalar.toDbVariants()[0].toLongLong() == 7);
    orm::DbVariant next = 3;
    scalar.append(next);
    REQUIRE(scalar.toDbVariants().size() == 2);
    REQUIRE(scalar.toDbVariants()[0].toLongLong() == 7);
    REQUIRE(scalar.toDbVariants()[1].toLongLong() == 3);
    empty.append(next);
    REQUIRE(empty.toDbVariants().size() == 1);
    REQUIRE(empty.toDbVariants()[0].toLongLong() == 3);
    auto copy = scalar;
    copy.append(next);
    REQUIRE(copy.toDbVariants().size() == 3);
    REQUIRE(scalar.toDbVariants().size() == 2);
    REQUIRE(orm::FilterVariant(std::vector<orm::DbVariant>{}).empty());
    REQUIRE(orm::FilterVariant(orm::DbVariant(0)).toDbVariants()[0].toLongLong() == 0);
}

TEST_CASE("LazyOrm generic filter setters survive conversion to every dialect", "[phase33][filter][state]")
{
    orm::LazyOrm query;
    query[orm::SELECT] = "items";
    query << "id";
    query[orm::GROUPBY].setFilter(orm::GROUPBY, {orm::FilterVariant(std::vector<orm::DbVariant>{"id", "kind"})});
    query[orm::ORDERBY].setFilter({"orderby", "kind", "id"});
    query[orm::LIMIT].setFilter(orm::LIMIT, {5, 2});
    for (const auto dbms : {orm::LazyOrm::MariaDB, orm::LazyOrm::Postgres, orm::LazyOrm::Sqlite3}) {
        const bool postgre = dbms == orm::LazyOrm::Postgres;
        REQUIRE(query.queryString(dbms) == dialectSql("SELECT `id` FROM items GROUP BY `id`,`kind` ORDER BY `kind`,`id` LIMIT 5 OFFSET 2 ;", postgre));
        const auto bound = query.buildParameterized(dbms);
        REQUIRE(bound.sql == dialectSql("SELECT `id` FROM items GROUP BY `id`,`kind` ORDER BY `kind`,`id` LIMIT ? OFFSET ? ;", postgre, true));
        REQUIRE(bound.params.size() == 2);
        REQUIRE(bound.params[0].toLongLong() == 5);
        REQUIRE(bound.params[1].toLongLong() == 2);
    }
}

TEST_CASE("repeated WHERE and HAVING operands retain all parameters", "[phase33][where][having][parameterized]")
{
    for (const auto dbms : {orm::LazyOrm::MariaDB, orm::LazyOrm::Postgres, orm::LazyOrm::Sqlite3}) {
        const bool postgre = dbms == orm::LazyOrm::Postgres;
        orm::LazyOrm query;
        query[orm::SELECT] = "items";
        query << "id";
        query.setNestedWhere(orm::WhereFilter{{"id", ">", 1}, {"AND"}, {"id", "<", 9}});
        query[orm::WHERE] = {{"id", ">", 1}};
        query[orm::GROUPBY] = "id";
        const orm::HavingFilter having{{"[func]COUNT(*)", ">", 2}};
        query.setNestedHaving(having);
        query.setNestedHaving(having);
        REQUIRE(query.queryString(dbms) == dialectSql("SELECT `id` FROM items WHERE ((`id` > '1') AND (`id` < '9')) AND (`id` > '1') GROUP BY `id` HAVING (COUNT(*) > '2') AND (COUNT(*) > '2') ;", postgre));
        const auto bound = query.buildParameterized(dbms);
        REQUIRE(bound.sql == dialectSql("SELECT `id` FROM items WHERE ((`id` > ?) AND (`id` < ?)) AND (`id` > ?) GROUP BY `id` HAVING (COUNT(*) > ?) AND (COUNT(*) > ?) ;", postgre, true));
        REQUIRE(bound.params.size() == 5);
        const std::vector<long long> expected{1, 9, 1, 2, 2};
        for (size_t i = 0; i < expected.size(); ++i) {
            REQUIRE(bound.params[i].typeName() == "int");
            REQUIRE(bound.params[i].toLongLong() == expected[i]);
        }
    }
}

TEST_CASE("COUNT CONTAINS and INSERT retain their established filter contract", "[phase33][composition][parameterized]")
{
    for (const auto dbms : {orm::LazyOrm::MariaDB, orm::LazyOrm::Postgres, orm::LazyOrm::Sqlite3}) {
        const bool postgre = dbms == orm::LazyOrm::Postgres;
        for (const auto type : {orm::COUNT, orm::CONTAINS, orm::INSERT}) {
            orm::LazyOrm query;
            query[type] = "items";
            query["id"] = 7;
            query[orm::WHERE] = {{"id", 2}};
            query[orm::GROUPBY] = "id";
            query[orm::Having::HAVING] = {{"id", 9}};
            query[orm::ORDERBY_DESC] = "id";
            query[orm::LIMIT] = 1;
            if (type == orm::INSERT) {
                REQUIRE(query.queryString(dbms) == dialectSql("INSERT INTO items (`id`) VALUES ('7') ;", postgre));
                REQUIRE(query.buildParameterized(dbms).sql == dialectSql("INSERT INTO items (`id`) VALUES (?) ;", postgre, true));
            } else {
                const std::string projection = type == orm::COUNT ? "COUNT(*) AS \"count\"" : "CASE WHEN COUNT(*) > 0 THEN TRUE ELSE FALSE END AS \"contains\"";
                REQUIRE(query.queryString(dbms) == "SELECT " + projection + dialectSql(" FROM items WHERE (`id` = '2') ;", postgre));
                REQUIRE(query.buildParameterized(dbms).sql == "SELECT " + projection + dialectSql(" FROM items WHERE (`id` = ?) ;", postgre, true));
            }
            REQUIRE(query.buildParameterized(dbms).params.size() == 1);
            REQUIRE(query.buildParameterized(dbms).params[0].toLongLong() == (type == orm::INSERT ? 7 : 2));
        }
    }
}

TEST_CASE("PostgreSQL regular INSERT IGNORE includes the requested RETURNING", "[phase33][postgres][parameterized]")
{
    orm::PostgreLazy query;
    query[orm::INSERT_IGNORE] = "items";
    query["id"] = 7;
    query.setPrimaryKey("id");
    QueryBuilderChecks::requireQuery(query, true,
        "INSERT INTO items (`id`) VALUES ('7') ON CONFLICT DO NOTHING returning id;",
        "INSERT INTO items (`id`) VALUES (?) ON CONFLICT DO NOTHING returning id;", {7});
}

TEST_CASE("ordinary write values agree on typed NULL and legacy sentinels", "[phase33][composition][parameterized]")
{
    for (const auto dbms : {orm::LazyOrm::MariaDB, orm::LazyOrm::Postgres, orm::LazyOrm::Sqlite3}) {
        const bool postgre = dbms == orm::LazyOrm::Postgres;
        for (const auto type : {orm::INSERT, orm::UPDATE, orm::BULK_INSERT}) {
            orm::LazyOrm query;
            query[type] = "items";
            const std::map<orm::DbVariant, orm::DbVariant> row{{"a", std::monostate{}}, {"b", "NULL"}, {"c", "true"}, {"d", "false"}, {"e", ""}};
            if (type == orm::BULK_INSERT) query.setProperties(std::list<std::map<orm::DbVariant, orm::DbVariant>>{row});
            else for (const auto &[key, value] : row) query.setProperty(key.toString(), value);
            const auto regular = type == orm::UPDATE
                ? "UPDATE items SET `a`=NULL,`b`=NULL,`c`=true,`d`=false,`e`='' ;"
                : "INSERT INTO items (`a`,`b`,`c`,`d`,`e`) VALUES (NULL,NULL,true,false,'') ;";
            const auto parameterized = type == orm::UPDATE
                ? "UPDATE items SET `a`=?,`b`=?,`c`=?,`d`=?,`e`=? ;"
                : "INSERT INTO items (`a`,`b`,`c`,`d`,`e`) VALUES (?,?,?,?,?) ;";
            REQUIRE(query.queryString(dbms) == dialectSql(regular, postgre));
            const auto bound = query.buildParameterized(dbms);
            REQUIRE(bound.sql == dialectSql(parameterized, postgre, true));
            REQUIRE(bound.params.size() == 5);
            REQUIRE(bound.params[0].typeName().empty());
            REQUIRE(bound.params[1].typeName().empty());
            REQUIRE(bound.params[2].typeName() == "boolean");
            REQUIRE(bound.params[2].toBool());
            REQUIRE(bound.params[3].typeName() == "boolean");
            REQUIRE_FALSE(bound.params[3].toBool());
            REQUIRE(bound.params[4].typeName() == "string");
            REQUIRE(bound.params[4].toString() == "");
        }
    }
}

TEMPLATE_TEST_CASE("condition filters retain construction and append-like assignment contracts",
                   "[phase41][where][having][state]", orm::WhereFilter, orm::HavingFilter)
{
    const std::string leading = std::is_same_v<TestType, orm::HavingFilter> ? " HAVING " : " WHERE ";
    const TestType raw(std::string("a = 1"));
    const TestType variant(orm::DbVariant("a = 1"));
    REQUIRE(raw == variant);
    REQUIRE(raw.toString() == leading + "a = 1 ");
    REQUIRE(TestType(orm::DbVariant{}).empty());

    const TestType leaf(std::vector<orm::DbVariant>{"a", 1});
    const TestType initializer(std::initializer_list<std::variant<std::vector<orm::DbVariant>, orm::DbVariant>>{
        orm::DbVariant("a"), orm::DbVariant(1)});
    REQUIRE(leaf == initializer);
    REQUIRE(leaf.nestedWhereFilters().empty());
    REQUIRE(leaf.nestedDbVariant().size() == 1);
    REQUIRE(leaf.nestedDbVariant().front().size() == 2);
    REQUIRE(leaf.toString() == leading + "`a` = '1' ");
    const TestType group(std::vector<orm::WhereFilter>{leaf});
    REQUIRE_FALSE(group == leaf); // Equality compares tree state, not SQL equivalence.
    REQUIRE(group.nestedDbVariant().empty());
    REQUIRE(group.nestedWhereFilters().size() == 1);

    TestType copy(leaf);
    REQUIRE(copy == leaf);
    copy = copy;
    copy = TestType{};
    REQUIRE(copy == leaf);
    copy = TestType(std::vector<orm::DbVariant>{"b", 2});
    REQUIRE(copy.toString() == leading + "(`a` = '1') AND (`b` = '2') ");
    REQUIRE(leaf.toString() == leading + "`a` = '1' ");
    copy.append(std::vector<orm::WhereFilter>{orm::WhereFilter(std::string("OR")), orm::WhereFilter{{"c", 3}}});
    // A vector append is a nested group; leading OR inside it has no left operand.
    REQUIRE(copy.toString() == leading + "(`a` = '1') AND (`b` = '2') AND (`c` = '3') ");
    copy.append({std::vector<orm::DbVariant>{"d", 4}, orm::DbVariant("OR"),
                 std::vector<orm::DbVariant>{"e", 5}});
    REQUIRE(copy.toString() == leading + "(`a` = '1') AND (`b` = '2') AND (`c` = '3') AND (`d` = '4') OR (`e` = '5') ");
    const std::vector<orm::WhereFilter> replacement{orm::WhereFilter{{"new", 6}}};
    copy.setWhereFilterVector(replacement);
    const auto replaced = copy;
    copy.setWhereFilterVector(replacement);
    REQUIRE(copy == replaced);
    copy.setWhereFilterVector({});
    REQUIRE(copy.empty());
    REQUIRE(copy.nestedWhereFilters().empty());
    REQUIRE(copy.nestedDbVariant().empty());
    copy.append(std::vector<orm::DbVariant>{"reused", 7});
    REQUIRE(copy.toString() == leading + "`reused` = '7' ");
}
