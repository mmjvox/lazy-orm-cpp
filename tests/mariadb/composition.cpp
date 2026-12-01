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
