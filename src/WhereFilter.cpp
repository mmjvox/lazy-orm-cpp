#include "WhereFilter.h"
#include "FilterSql.h"

namespace LazyOrm {

WhereFilter::~WhereFilter()
{
}

WhereFilter::WhereFilter(std::string str)
{
    if(str.empty()){
        return;
    }
    mNestedDbVariant.push_back({str});
}

WhereFilter::WhereFilter(std::initializer_list<WhereFilter> wfs) : mNestedWhereFilters(wfs.begin(), wfs.end()) {}

LazyOrm::WhereFilter::WhereFilter()
{
}

LazyOrm::WhereFilter::WhereFilter(DbVariant variant){
    if(variant.empty()){
        return;
    }
    mNestedDbVariant.push_back({variant});
}

LazyOrm::WhereFilter::WhereFilter(std::initializer_list<std::variant<std::vector<DbVariant>,DbVariant>> variants)
{
    this->append(variants);
}

LazyOrm::WhereFilter::WhereFilter(std::vector<DbVariant> variants)
{
    mNestedDbVariant.push_back(variants);
}

LazyOrm::WhereFilter::WhereFilter(std::vector<WhereFilter> wfs)
{
    this->setWhereFilterVector(wfs);
}

bool WhereFilter::operator==(const WhereFilter &other) const {
    return mNestedDbVariant == other.mNestedDbVariant &&
           mNestedWhereFilters == other.mNestedWhereFilters;
}

void WhereFilter::operator=(const WhereFilter &wf)
{
    if(this == &wf || wf.empty()){
        return;
    }
    makeNested();
    mNestedWhereFilters.push_back(wf);
}

bool WhereFilter::empty() const
{
    for (const auto &child : mNestedWhereFilters) {
        if (!child.empty()) {
            return false;
        }
    }
    for (const auto &items : mNestedDbVariant) {
        if (!items.empty() && (items.size() > 1 || !items[0].trim().empty())) {
            return false;
        }
    }
    return true;
}

const std::vector<WhereFilter>& WhereFilter::nestedWhereFilters() const
{
    return mNestedWhereFilters;
}

const std::vector<std::vector<DbVariant>>& WhereFilter::nestedDbVariant() const
{
    return mNestedDbVariant;
}

std::string WhereFilter::leadingString() const
{
    return " WHERE ";
}

bool WhereFilter::isWhereFilter() const{
    return (mNestedWhereFilters.size()>0);
}

bool WhereFilter::isVariantVaector() const{
    return (mNestedDbVariant.size()>0);
}


std::string WhereFilter::toString() const
{
    const auto body = FilterSql::render(*this, [this](const auto &items) {
        return string_join(" ", items);
    });
    return body.empty() ? "" : leadingString() + body + " ";
}

void WhereFilter::append(std::initializer_list<std::variant<std::vector<DbVariant>, DbVariant> > variants)
{
    std::vector<DbVariant> tempVector;
    for(const auto& filter : variants)
    {
        std::visit([this, &tempVector](auto&& arg) {
            using T = std::decay_t<decltype(arg)>;
            if constexpr (std::is_same_v<T, std::vector<LazyOrm::DbVariant>>) {
                if (!tempVector.empty()) {
                    this->append(tempVector);
                    tempVector.clear();
                }
                this->append(arg);
                // mNestedDbVariant.push_back(arg);
            }
            if constexpr (std::is_same_v<T, LazyOrm::DbVariant>) {
                tempVector.push_back(arg);
            }
        }, filter);
    }
    if(!tempVector.empty())
    {
        this->append(tempVector);
    }
}

void WhereFilter::append(std::vector<DbVariant> variants)
{
    if (!variants.empty()) {
        if(variants.size()==1)
        {
            const auto & var = variants.at(0).toUpperString();
            if(var=="AND" || var=="OR"  || var=="NOT" || var=="AND NOT" || var=="OR NOT")
            {
                makeNested();
                mNestedWhereFilters.emplace_back(std::vector<DbVariant>{var});
                return;
            }
        }
        if(variants.size()==2)
        {
            const auto & var1 = variants.at(0).toUpperString();
            const auto & var2 = variants.at(1).toUpperString();
            if((var1=="AND" || var1=="OR") && var2=="NOT")
            {
                makeNested();
                mNestedWhereFilters.emplace_back(std::vector<DbVariant>{var1+" "+var2});
                return;
            }
        }
        if (!mNestedWhereFilters.empty()) {
            mNestedWhereFilters.emplace_back(variants);
        } else if (!mNestedDbVariant.empty()) {
            makeNested();
            mNestedWhereFilters.emplace_back(variants);
        } else {
            mNestedDbVariant.push_back(variants);
        }
    }
    // mNestedDbVariant.push_back(variants);
}

void WhereFilter::append(std::vector<WhereFilter> wfs)
{
    if(wfs.empty()){
        return;
    }
    makeNested();
    mNestedWhereFilters.push_back(wfs);
}

void WhereFilter::setWhereFilterVector(std::vector<WhereFilter> wfs)
{
    mNestedDbVariant.clear();
    mNestedWhereFilters.swap(wfs);
}

void WhereFilter::makeNested()
{
    for (const auto &items : mNestedDbVariant) {
        mNestedWhereFilters.emplace_back(items);
    }
    mNestedDbVariant.clear();
}

std::string WhereFilter::string_join(const std::string &delimiter, const std::vector<DbVariant> &container) const
{
    if(container.size()==1){
        return container[0].toString();
    }

    if(container.size()==2){
        const bool isNull = container[1].typeName().empty() || container[1].toLowerString()=="null";
        return container[0].setBackTick() + (isNull ? " IS NULL" : " = " + container[1].setQuote());
    }

    if(container.size()==3){
        const auto value = FilterSql::value(container[2]);
        return container[0].setBackTick() + " " + container[1].toString() + " " + value;
    }

    if(container.size()==5 && container[1].toLowerString()=="between"){
        return container[0].setBackTick() + " " + container[1].toString() + " " + FilterSql::value(container[2]) + " " + container[3].toString() + " " + FilterSql::value(container[4]);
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
