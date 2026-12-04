#include "../query_builder_checks.h"

using Query = LazyOrm::PostgreLazy;
using Filter = LazyOrm::PostgreFilteringLazy;
using namespace QueryBuilderChecks;

TEST_CASE("PostgreSQL simple condition composition", "[phase33][where]") { simpleConditions<Query>(true); }
TEST_CASE("PostgreSQL nested AND OR NOT composition", "[phase33][where][parameterized]") { nestedConditions<Query>(true); }
TEST_CASE("PostgreSQL logical tokens do not consume raw SQL", "[phase33][where][parameterized]") { logicalTokenParsing<Query>(true); }
TEST_CASE("PostgreSQL repeated WHERE appends preserve ordering", "[phase33][where]") { appendConditions<Query>(true); }
TEST_CASE("PostgreSQL empty and replaced groups", "[phase33][where]") { emptyConditions<Query>(true); }
TEST_CASE("PostgreSQL NULL and string operands", "[phase33][where][parameterized]") { nullConditions<Query>(true); }
TEST_CASE("PostgreSQL WHERE GROUP HAVING ORDER LIMIT ordering", "[phase33][having][parameterized]") { havingConditions<Query>(true); }
TEST_CASE("PostgreSQL ORDER BY setter and append paths", "[phase33][filter]") { ordering<Filter>(true); }
TEST_CASE("PostgreSQL GROUP BY setter and append paths", "[phase33][filter]") { grouping<Filter>(true); }
TEST_CASE("PostgreSQL LIMIT representations retain their meanings", "[phase33][limit][parameterized]") { limits<Query>(true, false); }
TEST_CASE("PostgreSQL malformed LIMIT cannot become an unbounded query", "[phase33][limit]") { invalidLimits<Query, Filter>(true); }
TEST_CASE("PostgreSQL mutation clause compatibility", "[phase33][composition]") { mutations<Query>(true, false); }
TEST_CASE("PostgreSQL SQL fragments preserve whitespace", "[phase33][whitespace][parameterized]") { whitespace<Query>(true); }
TEST_CASE("PostgreSQL query state value semantics", "[phase33][state]") { state<Query>(true); }

TEST_CASE("PostgreSQL independent HAVING construction", "[phase41][having][parameterized]") { simpleHaving<Query>(true); }
TEST_CASE("PostgreSQL nested HAVING logical operators", "[phase41][having][parameterized]") { nestedHaving<Query>(true); }
TEST_CASE("PostgreSQL HAVING operands and parameter order", "[phase41][having][parameterized]") { havingValues<Query>(true); }
TEST_CASE("PostgreSQL HAVING append replacement copy and reuse", "[phase41][having][state]") { havingMutation<Query>(true); }
TEST_CASE("PostgreSQL opaque HAVING SQL", "[phase41][having][parameterized]") { rawHaving<Query>(true); }
TEST_CASE("PostgreSQL whitespace-only condition groups", "[phase41][where][having]") { emptyConditionRegression<Query>(true); }
TEST_CASE("PostgreSQL exact normalized operators and repeated NOT", "[phase41][where][having]") { logicalConditionRegression<Query>(true); }
TEST_CASE("PostgreSQL raw condition operand grouping", "[phase41][where][having]") { rawConditionGrouping<Query>(true); }
TEST_CASE("PostgreSQL bulk WHERE shares condition semantics", "[phase41][where][bulk_update][parameterized]") { bulkConditionRegression<Query>(true, false); }

TEST_CASE("PostgreSQL real DBMS execution is skipped", "[.phase33][.integration][postgres]")
{
    SKIP("Real DBMS execution is disabled for tests");
}
