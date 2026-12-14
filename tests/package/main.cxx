#include <LazyOrm.h>
#include <Result.h>
#include <string_view>

int main()
{
    LazyOrm::Result result;
    LazyOrm::MariadbLazy query("items", LazyOrm::SELECT);
    query << "id";
    return result.hasError() || query.queryString().empty() ||
           !std::string_view(LazyOrm::AbstractLazy::version).starts_with("1.1.");
}
