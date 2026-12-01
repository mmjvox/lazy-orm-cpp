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

TEST_CASE("SQLite real DBMS execution is skipped", "[.phase33][.integration][sqlite]")
{
    SKIP("Real DBMS execution is disabled for tests");
}
