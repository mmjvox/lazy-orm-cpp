#include "FilteringAbstractLazy.h"
#include "SqlComposition.h"

namespace LazyOrm {


Filters FilteringAbstractLazy::reservedFilter() const
{
    return mReservedFilter;
}

std::string FilteringAbstractLazy::filterStr(Filters f) const
{
    switch (f) {
    case Filters::LIMIT:
        return "LIMIT";
    case Filters::ORDERBY:
    case Filters::ORDERBY_DESC:
    case Filters::ORDERBY_ASC:
        return "ORDER BY";
    case Filters::GROUPBY:
        return "GROUP BY";
    default:
        return {};
    }
    return {};
}

const std::string FilteringAbstractLazy::setBackTickForOrderType(DbVariant var) const
{
    const auto &lowercaseArg = var.toLowerString();

    const auto descPos = lowercaseArg.rfind("[desc]");
    if(lowercaseArg.ends_with("[desc]")){
        return DbVariant(var.toString().substr(0, descPos)).setBackTick().append(" DESC");
    }

    const auto ascPos = lowercaseArg.rfind("[asc]");
    if(lowercaseArg.ends_with("[asc]")){
        return DbVariant(var.toString().substr(0, ascPos)).setBackTick().append(" ASC");
    }

    if(mOrderByType==ORDERBY_DESC){
       return var.setBackTick().append(" DESC");
    }

    if(mOrderByType==ORDERBY_ASC){
      return  var.setBackTick().append(" ASC");
    }

    return var.setBackTick();
}

const std::string FilteringAbstractLazy::setDoubleQuoteForOrderType(DbVariant var) const
{
    const auto &lowercaseArg = var.toLowerString();

    const auto descPos = lowercaseArg.rfind("[desc]");
    if(lowercaseArg.ends_with("[desc]")){
        return DbVariant(var.toString().substr(0, descPos)).setDoubleQuote().append(" DESC");
    }

    const auto ascPos = lowercaseArg.rfind("[asc]");
    if(lowercaseArg.ends_with("[asc]")){
        return DbVariant(var.toString().substr(0, ascPos)).setDoubleQuote().append(" ASC");
    }

    if(mOrderByType==ORDERBY_DESC){
       return var.setDoubleQuote().append(" DESC");
    }

    if(mOrderByType==ORDERBY_ASC){
      return  var.setDoubleQuote().append(" ASC");
    }

    return var.setDoubleQuote();
}

std::string FilteringAbstractLazy::filter_conditions() const
{
    std::string result = groupString();
    SqlComposition::append(result, orderbyString());
    SqlComposition::append(result, limitString());
    return result;
}



std::string FilteringAbstractLazy::filter_conditions_with_trim_consecutive_spaces(){
    return filter_conditions();
}

FilterVariant FilteringAbstractLazy::groupConditions() const
{
    return mGroupConditions;
}

FilterVariant FilteringAbstractLazy::orderConditions() const
{
    return mOrderConditions;
}

FilterVariant FilteringAbstractLazy::limitConditions() const
{
    return mLimitConditions;
}

FilteringAbstractLazy::FilteringAbstractLazy()
{
}

FilteringAbstractLazy &FilteringAbstractLazy::operator=(const FilteringAbstractLazy &other)
{
    copyStateFrom(other);
    return *this;
}

void FilteringAbstractLazy::copyStateFrom(const FilteringAbstractLazy &other)
{
    if (this == &other) return;
    auto limit = other.mLimitConditions;
    auto order = other.mOrderConditions;
    auto group = other.mGroupConditions;
    mReservedFilter = other.mReservedFilter;
    mOrderByType = other.mOrderByType;
    mLimitConditions = std::move(limit);
    mOrderConditions = std::move(order);
    mGroupConditions = std::move(group);
}

void FilteringAbstractLazy::setFilterForReserved(const FilterVariant &variant)
{
  setFilter(mReservedFilter, variant);
  mReservedFilter = Filters::None;
}

void FilteringAbstractLazy::setFilterForReserved(const std::initializer_list<std::pair<LazyOrm::Filters,LazyOrm::FilterVariant>> &variantList)
{
    for(const auto &pair : variantList){
        mReservedFilter = pair.first;
        setFilterForReserved(pair.second);
    }
}

void FilteringAbstractLazy::setFilter(std::initializer_list<LazyOrm::FilterVariant> filterVariantList)
{
    auto conditions = SqlComposition::flatten(filterVariantList);

    if(conditions.size()<1)
    {
        return;
    }

    const auto filter = conditions.at(0).toLowerString();

    if(filter=="orderby" || filter=="orderby_asc" || filter=="orderby_desc")
    {
        conditions.erase(conditions.begin());
        const auto direction = filter == "orderby_asc" ? ORDERBY_ASC :
                               filter == "orderby_desc" ? ORDERBY_DESC : ORDERBY;
        setFilter(direction, FilterVariant(conditions));
    }
    else if(filter=="groupby")
    {
        conditions.erase(conditions.begin());
        setFilter(GROUPBY, FilterVariant(conditions));
    }
    else if(filter=="limit")
    {
        conditions.erase(conditions.begin());
        setFilter(LIMIT, FilterVariant(conditions));
    }
}

//template <typename T>
//void FilteringAbstractLazy::setFilter(const Filters &filter, T&& arg)
void FilteringAbstractLazy::setFilter(const Filters &filter, std::initializer_list<LazyOrm::FilterVariant> filterVariantList)
{
    switch (filter) {
    case Filters::ORDERBY:
    case Filters::ORDERBY_DESC:
    case Filters::ORDERBY_ASC:{
            setOrderConditions(filterVariantList);
            mOrderByType = filter;
        }
        break;
    case Filters::GROUPBY:
        setGroupConditions(filterVariantList);
        break;
    case Filters::LIMIT:
        setLimitConditions(filterVariantList);
        break;
    default:
        break;
    }
}

void FilteringAbstractLazy::setFilter(const Filters &filter, FilterVariant filterVariant)
{
    switch (filter) {
    case Filters::LIMIT:
        mLimitConditions = std::move(filterVariant);
        break;
    case Filters::ORDERBY:
    case Filters::ORDERBY_DESC:
    case Filters::ORDERBY_ASC:
        mOrderByType = filter;
        mOrderConditions = std::move(filterVariant);
        break;
    case Filters::GROUPBY:
        mGroupConditions = std::move(filterVariant);
        break;
    default:
        break;
    }
}

FilteringAbstractLazy& FilteringAbstractLazy::operator[](const Filters &filter)
{
    mReservedFilter = filter;
    if(filter == ORDERBY || filter == ORDERBY_DESC || filter == ORDERBY_ASC){
        mOrderByType = filter;
    }
    return *this;
}

void FilteringAbstractLazy::operator=(const FilterVariant &variant)
{
  setFilterForReserved(variant);
}

void FilteringAbstractLazy::appendFilter(const Filters &filter, DbVariant &dbVariant)
{
    switch (filter) {
    case None:
        break;
    case ORDERBY:
    case ORDERBY_DESC:
    case ORDERBY_ASC:
        mOrderConditions.append(dbVariant);
        if (filter != ORDERBY) {
            mOrderByType = filter;
        }
        break;
    case LIMIT:
        mLimitConditions.append(dbVariant);
        break;
    case GROUPBY:
        mGroupConditions.append(dbVariant);
        break;
    }
}

void FilteringAbstractLazy::setDESC(bool desc)
{
    if(desc){
        mOrderByType = ORDERBY_DESC;
    }
    else if(mOrderByType == ORDERBY_DESC and !desc){
        mOrderByType = ORDERBY;
    }
}

void FilteringAbstractLazy::setASC(bool asc)
{
    if(asc){
        mOrderByType = ORDERBY_ASC;
    }
    else if(mOrderByType == ORDERBY_ASC and !asc){
        mOrderByType = ORDERBY;
    }
}

std::string FilteringAbstractLazy::string_join(const std::string &delimiter, const std::vector<DbVariant> &container, QuoteFor setQuote) const
{
  size_t size = container.size();
  std::string output;
  for(size_t i = 0; i < size; ++i) {
        if (container[i].trim().empty()) {
            continue;
        }
        if (!output.empty()) {
            output.append(delimiter);
        }
        if(setQuote==GroupType){
            output.append(container[i].setBackTick());
        }
        else if(setQuote==OrderType){
            output.append(setBackTickForOrderType(container[i]));
        }
        else if(setQuote==LimitType){
            output.append(container[i].toString());
        }
        else {
            output.append(container[i].toString());
        }
  }
  return output;
}

}
