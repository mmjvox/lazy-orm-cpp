#ifndef LAZYORM_TRANSACTION_CHECKS_H
#define LAZYORM_TRANSACTION_CHECKS_H

#include "LazyTransaction.h"

#include <catch2/catch_all.hpp>
#include <string>
#include <vector>

namespace TransactionChecks {

inline LazyOrm::LazyOrm rawQuery(const std::string &sql)
{
    LazyOrm::LazyOrm query;
    query[LazyOrm::RAW_QUERY] = sql;
    return query;
}

template<class Backend>
void requireSql(Backend &transaction, const std::string &body,
                const std::string &begin, const std::string &commit)
{
    const std::string expected = begin + " " + body + commit;
    REQUIRE(transaction.queryString() == expected);
    REQUIRE(transaction.queryStringWithoutBegining() == body);
    REQUIRE(transaction.query_with_trim_consecutive_spaces() == expected);
    // Both generation methods must be repeatable and leave the collection intact.
    REQUIRE(transaction.queryStringWithoutBegining() == body);
    REQUIRE(transaction.queryString() == expected);
}

template<class Backend>
void preserveSql(const std::vector<std::string> &statements,
                 const std::string &begin, const std::string &commit,
                 LazyOrm::LazyTransaction::DBMS_TYPE dbms)
{
    Backend transaction;
    LazyOrm::LazyTransaction lazy;
    std::string body;
    for (const auto &sql : statements) {
        CAPTURE(sql);
        const auto query = rawQuery(sql);
        transaction.append(query);
        lazy.append(query);
        body += sql + " ";

        requireSql(transaction, body, begin, commit);
        REQUIRE(lazy.queryString(dbms) == begin + " " + body + commit);
        REQUIRE(lazy.queryStringWithoutBegining(dbms) == body);
        REQUIRE(lazy.query_with_trim_consecutive_spaces(dbms) == begin + " " + body + commit);
    }
    const auto stored = transaction.queries();
    REQUIRE(stored.size() == statements.size());
    for (std::size_t i = 0; i < statements.size(); ++i) {
        Backend single({stored[i]});
        requireSql(single, statements[i] + " ", begin, commit);
    }
}

template<class Backend>
void orderedStatements(const std::string &begin, const std::string &commit)
{
    auto first = rawQuery("SELECT 'first';");
    const auto second = rawQuery("SELECT 'second';");
    const auto third = rawQuery("SELECT 'third';");
    const std::string body = "SELECT 'first'; SELECT 'second'; SELECT 'third'; ";

    Backend appended;
    appended.append(first);
    appended.append(second);
    appended.append(third);
    Backend initialized({first, second, third});
    // append() and initializer-list construction store values, not references.
    first[LazyOrm::RAW_QUERY] = "SELECT 'changed';";
    requireSql(appended, body, begin, commit);
    requireSql(initialized, body, begin, commit);

    const auto stored = appended.queries();
    REQUIRE(stored.size() == 3);
    Backend rebuilt({stored[0], stored[1], stored[2]});
    requireSql(rebuilt, body, begin, commit);
}

template<class Backend>
void emptyTransaction(const std::string &begin, const std::string &commit)
{
    Backend empty;
    requireSql(empty, "", begin, commit);
    REQUIRE(empty.queries().empty());

    Backend initialized(std::initializer_list<LazyOrm::LazyOrm>{});
    requireSql(initialized, "", begin, commit);
    initialized.append(rawQuery("SELECT 1;"));
    requireSql(initialized, "SELECT 1; ", begin, commit);
}

template<class Backend>
void independentCopies(const std::string &begin, const std::string &commit)
{
    Backend source({rawQuery("SELECT 'first';"), rawQuery("SELECT 'second';")});
    const LazyOrm::Transaction &base = source;
    Backend fromBase(base);
    Backend copied(source);
    Backend assigned({rawQuery("SELECT 'stale';")});
    assigned = base;
    Backend sameTypeAssigned({rawQuery("SELECT 'stale';")});
    sameTypeAssigned = source;
    const std::string original = "SELECT 'first'; SELECT 'second'; ";

    requireSql(source, original, begin, commit);
    requireSql(fromBase, original, begin, commit);
    requireSql(copied, original, begin, commit);
    requireSql(assigned, original, begin, commit);
    requireSql(sameTypeAssigned, original, begin, commit);

    source.append(rawQuery("SELECT 'source';"));
    requireSql(source, original + "SELECT 'source'; ", begin, commit);
    for (Backend *copy : {&fromBase, &copied, &assigned, &sameTypeAssigned}) {
        requireSql(*copy, original, begin, commit);
        copy->append(rawQuery("SELECT 'copy';"));
        requireSql(*copy, original + "SELECT 'copy'; ", begin, commit);
    }
    requireSql(source, original + "SELECT 'source'; ", begin, commit);

    // queries() returns an independent collection with independent statements.
    auto snapshot = source.queries();
    snapshot[0][LazyOrm::RAW_QUERY] = "SELECT 'snapshot';";
    snapshot.erase(snapshot.begin() + 1);
    snapshot.push_back(rawQuery("SELECT 'snapshot tail';"));
    requireSql(source, original + "SELECT 'source'; ", begin, commit);
    Backend snapshotTransaction({snapshot[0], snapshot[1], snapshot[2]});
    requireSql(snapshotTransaction,
               "SELECT 'snapshot'; SELECT 'source'; SELECT 'snapshot tail'; ", begin, commit);

    const LazyOrm::Transaction &self = assigned;
    assigned = self;
    requireSql(assigned, original + "SELECT 'copy'; ", begin, commit);
    Backend empty;
    assigned = static_cast<const LazyOrm::Transaction &>(empty);
    requireSql(assigned, "", begin, commit);
    assigned.append(rawQuery("SELECT 'after empty assignment';"));
    requireSql(assigned, "SELECT 'after empty assignment'; ", begin, commit);
}

template<class Backend>
void lazyDispatch(LazyOrm::LazyTransaction::DBMS_TYPE dbms,
                  const std::string &begin, const std::string &commit,
                  const std::string &quote)
{
    LazyOrm::LazyOrm insert;
    insert[LazyOrm::INSERT] = "messages";
    insert["content"] = "hello    world";
    LazyOrm::LazyOrm select;
    select[LazyOrm::SELECT] = "messages";
    select << "content";
    const std::string column = quote + "content" + quote;
    const std::string body = "INSERT INTO messages (" + column +
        ") VALUES ('hello    world') ; SELECT " + column + " FROM messages; ";

    Backend backend({insert, select});
    requireSql(backend, body, begin, commit);
    LazyOrm::LazyTransaction lazy({insert, select});
    REQUIRE(lazy.queryString(dbms) == begin + " " + body + commit);
    REQUIRE(lazy.queryStringWithoutBegining(dbms) == body);
    REQUIRE(lazy.query_with_trim_consecutive_spaces(dbms) == begin + " " + body + commit);

    LazyOrm::LazyTransaction appended;
    appended.append(insert);
    appended.append(select);
    REQUIRE(appended.queryString(dbms) == lazy.queryString(dbms));
    REQUIRE(appended.queryStringWithoutBegining(dbms) == body);
    LazyOrm::LazyTransaction copied(lazy);
    LazyOrm::LazyTransaction assigned({rawQuery("SELECT 'stale';")});
    assigned = lazy;
    lazy.append(rawQuery("SELECT 'source';"));
    for (auto *copy : {&copied, &assigned}) {
        REQUIRE(copy->queryString(dbms) == begin + " " + body + commit);
        copy->append(rawQuery("SELECT 'copy';"));
        REQUIRE(copy->queryString(dbms) == begin + " " + body + "SELECT 'copy'; " + commit);
        REQUIRE(copy->queryStringWithoutBegining(dbms) == body + "SELECT 'copy'; ");
    }
    REQUIRE(lazy.queryString(dbms) == begin + " " + body + "SELECT 'source'; " + commit);
    REQUIRE(lazy.queries().size() == 3);
    auto snapshot = lazy.queries();
    snapshot.clear();
    REQUIRE(lazy.queryStringWithoutBegining(dbms) == body + "SELECT 'source'; ");

    const LazyOrm::Transaction &base = lazy;
    Backend converted(base);
    REQUIRE(converted.queryString() == lazy.queryString(dbms));
    LazyOrm::LazyTransaction empty;
    REQUIRE(empty.queryString(dbms) == begin + " " + commit);
    REQUIRE(empty.queryStringWithoutBegining(dbms) == "");
    REQUIRE(empty.query_with_trim_consecutive_spaces(dbms) == begin + " " + commit);
}

inline void unsupportedDispatch()
{
    const LazyOrm::LazyTransaction lazy({rawQuery("SELECT 1;")});
    // 3 is within the enum's representable range but has no supported DBMS.
    const auto unsupported = static_cast<LazyOrm::LazyTransaction::DBMS_TYPE>(3);
    REQUIRE(lazy.queryString(unsupported) == "");
    REQUIRE(lazy.queryStringWithoutBegining(unsupported) == "");
    REQUIRE(lazy.query_with_trim_consecutive_spaces(unsupported) == "");
    REQUIRE(lazy.queryString() == "");
    REQUIRE(lazy.queryStringWithoutBegining() == "");
    LazyOrm::LazyTransaction copy(lazy);
    LazyOrm::Transaction &base = copy;
    REQUIRE(base.queryString() == "");
    REQUIRE(base.queryStringWithoutBegining() == "");
    REQUIRE(base.query_with_trim_consecutive_spaces() == "");
    REQUIRE(copy.queries().size() == 1);
}

} // namespace TransactionChecks

#endif
