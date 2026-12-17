#include <LazyOrm.h>
#include <Result.h>
#include <string_view>

int main()
{
    LazyOrm::Result result;
    LazyOrm::MariadbLazy query("items", LazyOrm::SELECT);
    query << "id";
    LazyOrm::PostgreLazy pg("items", LazyOrm::SELECT);
    pg << "id";
    pg[LazyOrm::WHERE] = {{"id", 7}};
    const auto bound = pg.buildParameterized();
    return result.hasError() ||
           query.queryString() != "SELECT `id` FROM items;" ||
           bound.sql != R"(SELECT "id" FROM items WHERE ("id" = $1) ;)" ||
           bound.params.size() != 1 ||
           !std::string_view(LazyOrm::AbstractLazy::version).starts_with("1.2.");
}
