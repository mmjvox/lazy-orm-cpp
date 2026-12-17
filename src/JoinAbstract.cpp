#include "JoinAbstract.h"
#include "SqlComposition.h"
#include <set>

namespace LazyOrm {

JoinAbstract::JoinAbstract() {}

JoinAbstract &JoinAbstract::operator=(const JoinAbstract &other)
{
    if (this != &other) {
        WhereFilter where(other.mWhereFilter);
        HavingFilter having(other.mHavingFilter);
        auto joined = other.mJoinedOnes;
        mPrimaryOne = other.mPrimaryOne;
        mJoinedOnes.swap(joined);
        // WHERE assignment deliberately appends. Object assignment must copy
        // the actual condition tree, including an empty replacement.
        mWhereFilter.mNestedDbVariant.swap(where.mNestedDbVariant);
        mWhereFilter.mNestedWhereFilters.swap(where.mNestedWhereFilters);
        mHavingFilter.mNestedDbVariant.swap(having.mNestedDbVariant);
        mHavingFilter.mNestedWhereFilters.swap(having.mNestedWhereFilters);
    }
    return *this;
}

LazyOrm &JoinAbstract::operator[](const enum Primary &primary)
{
    return mPrimaryOne;
}

const LazyOrm & JoinAbstract::primaryOne() const
{
    return mPrimaryOne;
}

std::vector<Joined> &JoinAbstract::operator[](const enum Joins &joinType)
{
    return mJoinedOnes;
}

std::string JoinAbstract::minQueryString() const
{
    const auto table = SqlComposition::mariaIdentifier(mPrimaryOne.tableName());
    if (table.empty() || DbVariant(mPrimaryOne.tableName()).trim().empty()) {
        return {};
    }
    std::string queryString = "SELECT \n";
    std::vector<std::string> projections;
    const auto primaryProperties = propertiesToJoinedString(mPrimaryOne);
    if (!mPrimaryOne.properties().empty() && primaryProperties.empty()) {
        return {};
    }
    if (!primaryProperties.empty()) {
        projections.push_back(primaryProperties);
    }
    for(const auto &joinedItem : mJoinedOnes){
        const auto properties = propertiesToJoinedString(joinedItem.joinedOne);
        if (!joinedItem.joinedOne.properties().empty() && properties.empty()) {
            return {};
        }
        if (!properties.empty()) {
            projections.push_back(properties);
        }
    }
    if (projections.empty()) {
        return {};
    }
    queryString.append(string_join(", \n", projections));
    queryString.append(" \n");

    queryString.append("FROM ");
    queryString.append(table);
    queryString.append(" \n");

    std::set<std::string> tables{mPrimaryOne.tableName()};
    for(const auto &joinedItem : mJoinedOnes){
        if (!tables.insert(joinedItem.joinedOne.tableName()).second) {
            return {}; // This API has no table aliases for self/repeated joins.
        }
        const auto joined = joinedToString(joinedItem);
        if (joined.empty()) {
            return {};
        }
        queryString.append(joined);
        queryString.append(" \n");
    }

    return queryString;
}

std::string JoinAbstract::query_with_trim_consecutive_spaces() const
{
    return queryString();
}

std::string JoinAbstract::string_join(const std::string &delimiter, const std::vector<std::string> &container) const
{
    size_t size = container.size();
    size_t endPos = container.size()-1;
    std::string output;
    for(size_t i = 0; i < size; ++i) {
        output.append(container[i]);
        if(i!=endPos){
            output.append(delimiter);
        }
    }
    return output;
}

}
