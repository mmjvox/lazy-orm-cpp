#include "FilteringLazy.h"
#include "SqlComposition.h"

namespace LazyOrm {

FilteringLazy::FilteringLazy() {

}

FilteringLazy::FilteringLazy(const FilteringAbstractLazy &abstractLaz)
{
    *this = abstractLaz;
}

void FilteringLazy::operator=(const FilteringAbstractLazy &abstractLaz)
{
    copyStateFrom(abstractLaz);
}

void FilteringLazy::setLimitConditions(const std::initializer_list<FilterVariant> &filtersList)
{
    const auto values = SqlComposition::flatten(filtersList);
    mLimitConditions = values.size() == 1 ? FilterVariant(values.front()) : FilterVariant(values);
}

void FilteringLazy::setOrderConditions(const std::initializer_list<FilterVariant> &filtersList)
{
    mOrderConditions = SqlComposition::flatten(filtersList);
}

void FilteringLazy::setGroupConditions(const std::initializer_list<FilterVariant> &filtersList)
{
    mGroupConditions = SqlComposition::flatten(filtersList);
}

std::string FilteringLazy::orderbyString() const
{
    return {};
}

std::string FilteringLazy::limitString() const
{
    return {};
}

std::string FilteringLazy::groupString() const
{
    return {};
}


}
