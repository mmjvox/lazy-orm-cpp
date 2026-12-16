#include "WhereFilterPostgre.h"
#include "FilterSql.h"
#include <iostream>

namespace LazyOrm {

WhereFilterPostgre::WhereFilterPostgre() {
}

WhereFilterPostgre::WhereFilterPostgre(const WhereFilter &wf)
{
    WhereFilter::mNestedDbVariant = wf.nestedDbVariant();
    std::vector<WhereFilter> filters(wf.nestedWhereFilters());
    WhereFilter::mNestedWhereFilters.swap(filters);
}


std::string WhereFilterPostgre::string_join(const std::string &delimiter, const std::vector<DbVariant> &container) const
{
    (void)delimiter;
    bool ok = true;
    const std::string rendered = FilterSql::condition(container, SqlComposition::Dialect::PostgreSQL, {}, &ok);
    return ok ? rendered : std::string{};
}

}
