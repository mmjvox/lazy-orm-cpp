#include "../query_builder_checks.h"

using Query = LazyOrm::MariadbLazy;
using Filter = LazyOrm::MariadbFilteringLazy;
using namespace QueryBuilderChecks;

TEST_CASE("MariaDB simple condition composition", "[phase33][where]") { simpleConditions<Query>(false); }
TEST_CASE("MariaDB nested AND OR NOT composition", "[phase33][where][parameterized]") { nestedConditions<Query>(false); }
TEST_CASE("MariaDB logical tokens do not consume raw SQL", "[phase33][where][parameterized]") { logicalTokenParsing<Query>(false); }
TEST_CASE("MariaDB repeated WHERE appends preserve ordering", "[phase33][where]") { appendConditions<Query>(false); }
TEST_CASE("MariaDB empty and replaced groups", "[phase33][where]") { emptyConditions<Query>(false); }
TEST_CASE("MariaDB NULL and string operands", "[phase33][where][parameterized]") { nullConditions<Query>(false); }
TEST_CASE("MariaDB WHERE GROUP HAVING ORDER LIMIT ordering", "[phase33][having][parameterized]") { havingConditions<Query>(false); }
TEST_CASE("MariaDB ORDER BY setter and append paths", "[phase33][filter]") { ordering<Filter>(false); }
TEST_CASE("MariaDB GROUP BY setter and append paths", "[phase33][filter]") { grouping<Filter>(false); }
TEST_CASE("MariaDB LIMIT representations retain their meanings", "[phase33][limit][parameterized]") { limits<Query>(false, true); }
TEST_CASE("MariaDB malformed LIMIT cannot become an unbounded query", "[phase33][limit]") { invalidLimits<Query, Filter>(false); }
TEST_CASE("MariaDB mutation clause compatibility", "[phase33][composition]") { mutations<Query>(false, true); }
TEST_CASE("MariaDB SQL fragments preserve whitespace", "[phase33][whitespace][parameterized]") { whitespace<Query>(false); }
TEST_CASE("MariaDB query state value semantics", "[phase33][state]") { state<Query>(false); }

TEST_CASE("MariaDB independent HAVING construction", "[phase41][having][parameterized]") { simpleHaving<Query>(false); }
TEST_CASE("MariaDB nested HAVING logical operators", "[phase41][having][parameterized]") { nestedHaving<Query>(false); }
TEST_CASE("MariaDB HAVING operands and parameter order", "[phase41][having][parameterized]") { havingValues<Query>(false); }
TEST_CASE("MariaDB HAVING append replacement copy and reuse", "[phase41][having][state]") { havingMutation<Query>(false); }
TEST_CASE("MariaDB opaque HAVING SQL", "[phase41][having][parameterized]") { rawHaving<Query>(false); }
TEST_CASE("MariaDB whitespace-only condition groups", "[phase41][where][having]") { emptyConditionRegression<Query>(false); }
TEST_CASE("MariaDB exact normalized operators and repeated NOT", "[phase41][where][having]") { logicalConditionRegression<Query>(false); }
TEST_CASE("MariaDB raw condition operand grouping", "[phase41][where][having]") { rawConditionGrouping<Query>(false); }
TEST_CASE("MariaDB bulk WHERE shares condition semantics", "[phase41][where][bulk_update][parameterized]") { bulkConditionRegression<Query>(false, true); }
