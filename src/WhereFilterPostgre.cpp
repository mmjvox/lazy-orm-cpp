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
    if(container.size()==1){
        return container[0].toString();
    }

    if(container.size()==2){
        const bool isNull = container[1].typeName().empty() || container[1].toLowerString()=="null";
        return container[0].setDoubleQuote() + (isNull ? " IS NULL" : " = " + container[1].setQuote());
    }

    if(container.size()==3){
        const auto value = FilterSql::value(container[2]);
        return container[0].setDoubleQuote() + " " + container[1].toString() + " " + value;
    }

    if(container.size()==5 && container[1].toLowerString()=="between"){
        return container[0].setDoubleQuote() + " " + container[1].toString() + " " + FilterSql::value(container[2]) + " " + container[3].toString() + " " + FilterSql::value(container[4]);
    }

    size_t size = container.size();
    size_t endPos = container.size()-1;
    std::string output;
    for(size_t i = 0; i < size; ++i) {
        output.append(container[i].toString());
        if(i!=endPos){
            output.append(delimiter);
        }
    }
    return output;
}

}
