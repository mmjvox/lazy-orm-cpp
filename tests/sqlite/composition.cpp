#include "../query_builder_checks.h"

using Query = LazyOrm::SqliteLazy;
using Filter = LazyOrm::SqliteFilteringLazy;
using namespace QueryBuilderChecks;

TEST_CASE("SQLite simple condition composition", "[phase33][where]") { simpleConditions<Query>(false); }
TEST_CASE("SQLite nested AND OR NOT composition", "[phase33][where][parameterized]") { nestedConditions<Query>(false); }
TEST_CASE("SQLite logical tokens do not consume raw SQL", "[phase33][where][parameterized]") { logicalTokenParsing<Query>(false); }
TEST_CASE("SQLite repeated WHERE appends preserve ordering", "[phase33][where]") { appendConditions<Query>(false); }
TEST_CASE("SQLite empty and replaced groups", "[phase33][where]") { emptyConditions<Query>(false); }
TEST_CASE("SQLite NULL and string operands", "[phase33][where][parameterized]") { nullConditions<Query>(false); }
TEST_CASE("SQLite WHERE GROUP HAVING ORDER LIMIT ordering", "[phase33][having][parameterized]") { havingConditions<Query>(false); }
TEST_CASE("SQLite ORDER BY setter and append paths", "[phase33][filter]") { ordering<Filter>(false); }
TEST_CASE("SQLite GROUP BY setter and append paths", "[phase33][filter]") { grouping<Filter>(false); }
TEST_CASE("SQLite LIMIT representations retain their meanings", "[phase33][limit][parameterized]") { limits<Query>(false, false); }
TEST_CASE("SQLite malformed LIMIT cannot become an unbounded query", "[phase33][limit]") { invalidLimits<Query, Filter>(false); }
TEST_CASE("SQLite mutation clause compatibility", "[phase33][composition]") { mutations<Query>(false, false); }
TEST_CASE("SQLite SQL fragments preserve whitespace", "[phase33][whitespace][parameterized]") { whitespace<Query>(false); }
TEST_CASE("SQLite query state value semantics", "[phase33][state]") { state<Query>(false); }

TEST_CASE("SQLite independent HAVING construction", "[phase41][having][parameterized]") { simpleHaving<Query>(false); }
TEST_CASE("SQLite nested HAVING logical operators", "[phase41][having][parameterized]") { nestedHaving<Query>(false); }
TEST_CASE("SQLite HAVING operands and parameter order", "[phase41][having][parameterized]") { havingValues<Query>(false); }
TEST_CASE("SQLite HAVING append replacement copy and reuse", "[phase41][having][state]") { havingMutation<Query>(false); }
TEST_CASE("SQLite opaque HAVING SQL", "[phase41][having][parameterized]") { rawHaving<Query>(false); }
TEST_CASE("SQLite whitespace-only condition groups", "[phase41][where][having]") { emptyConditionRegression<Query>(false); }
TEST_CASE("SQLite exact normalized operators and repeated NOT", "[phase41][where][having]") { logicalConditionRegression<Query>(false); }
TEST_CASE("SQLite raw condition operand grouping", "[phase41][where][having]") { rawConditionGrouping<Query>(false); }
TEST_CASE("SQLite bulk WHERE shares condition semantics", "[phase41][where][bulk_update][parameterized]") { bulkConditionRegression<Query>(false, false); }

TEST_CASE("SQLite real DBMS execution is skipped", "[.phase33][.integration][sqlite]")
{
    SKIP("Real DBMS execution is disabled for tests");
}
