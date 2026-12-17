# Public API inventory and compatibility notes

Phase 7 covers the 23 headers in `include/` and the four public headers from
`lazy-variant` at `4a9fca85aca9eb01adadf8e6ef0d33d189024854`. The baseline is
`2163b231940fba3c52cba2e50070536508dbbb23`. See the [API reference](api.md)
for examples and the [use cases](usecases.md) for complete operations.

## Building a query

The primary interface uses a C++ object for the query, keys for its properties,
and arrays for clauses, conditions and batches. Both styles edit the same state.

| Intent | Object and array syntax | Function syntax |
| --- | --- | --- |
| Select an operation and table | `q[SELECT] = "users"` | `q.setQueryType(SELECT)` and `q.setTableName("users")` |
| Project columns | `q << "id" << "name"` | `q.setProperties({"id", "name"})` |
| Supply a value | `q["name"] = "Lee"` or `q << pair{"name", "Lee"}` | `q.setProperty("name", "Lee")` or `q.setProperties({{"name", "Lee"}})` |
| Restrict rows | `q[WHERE] = {{"active", true}, {"OR"}, {"id", 7}}` | `q.setNestedWhere(tree)` or `q[WHERE].append(...)` |
| Group and restrict groups | `q[GROUPBY] = {{"team"}}` and `q[Having::HAVING] = {{"[func]COUNT(*)", ">", 2}}` | `f.setFilter(GROUPBY, {"team"})` and `q.setNestedHaving(tree)` |
| Sort and paginate | `q[ORDERBY_DESC] = "id"` and `q[LIMIT] = {{10, 5}}` | `f.setFilter(ORDERBY_DESC, "id")` and `f.setFilter(LIMIT, {10, 5})` |
| Count projected values | `q[COUNT_PROPS] = {"*"}` | `q.setCountType({"*"})` |
| Configure keys | `q[PrimaryKey] = "id"` and `q[UniqueKeys] = {"name"}` | `q.setPrimaryKey("id")` and `q.setUniqueKeys({"name"})` |
| Replace batch | `q.setProperties({{{"id", 1}}, {{"id", 2}}})` | `q.setProperties(rows)` with a list of maps |
| Join | `join[Primary] = q` and `join[Joins] = {{LeftJoin, other, "user_id", "id"}}` | `join[Joins].emplace_back(LeftJoin, other, "user_id", "id")` |
| Compose statements | `TransactionSqlite tx({first, second})` | `tx.append(first)` then `tx.append(second)` on a fresh transaction |

`f` can be a dialect filter passed to `q.setFilter(f)` or the filter reference
returned by a clause subscript. Explicit functions also support incremental
construction from runtime containers, replacing or clearing a condition tree,
inspecting snapshots, converting dialects and rendering individual clauses.
There is no JSON parser in this interface.

## Inventory conventions

All names are in `LazyOrm` unless qualified. Each class is in its namesake
header unless grouped below. For compactness, `S` means `std::string`, `V`
means `DbVariant`, `Vec<T>` means `std::vector<T>`, `IL<T>` means
`std::initializer_list<T>`, `Row` means `std::map<V,V>` and `Batch` means
`std::list<Row>`. These abbreviations are local to this document. Arguments
by value omit top-level `const`. Getters and renderers are const unless marked.
Derived classes retain the accessible inherited members except where hidden.

### Operation and selector types

| Header | Public enum or constant | Values in declaration order |
| --- | --- | --- |
| `AbstractLazy.h` | `Query` (int) | `UNDEFINED=-1`, `INIT=0`, then `INSERT=10`, `SELECT=11`, `UPDATE=12`, `DELETE=13`, `INSERT_UPDATE=14`, `BULK_INSERT=15`, `INSERT_IGNORE=16`, `BULK_UPDATE=17`, `SELECT_DISTINCT=18`, `CONTAINS=19`, `COUNT=20`, `RAW_QUERY=21` |
| `AbstractLazy.h` | `Count`, `Primary_Key`, `Unique_Keys` | `COUNT_PROPS=0`, `PrimaryKey=0`, `UniqueKeys=0` respectively |
| `AbstractLazy.h` | `AbstractLazy::ParameterDialect` (scoped) | `PostgreSQL=0`, `MariaDB=1`, `SQLite=2` |
| `AbstractLazy.h` | `AbstractLazy::version` | Static `const char*` pointing to the build version. The pointer itself is mutable. |
| `LazyOrm.h`, `LazyTransaction.h` | Each class's `DBMS_TYPE` (unsigned int) | Distinct types with `Postgres=0`, `MariaDB=1`, `Sqlite3=2` |
| `DbVariant.h` | `Filters` (int) | `None=-10`, `ORDERBY=1`, `ORDERBY_DESC=2`, `ORDERBY_ASC=3`, `LIMIT=4`, `GROUPBY=5` |
| `DbVariant.h` | `NestedWhere`, scoped `Having` | `NNone=-10`, `WHERE=0` or `HAVING=0`, `AND=1`, `OR=2`, `NOT=3` |
| `JoinAbstract.h` | `enum Primary`, `enum Joins` | Each has a same-named enumerator equal to zero |
| `JoinAbstract.h` | `JoinRole` (unsigned int) | `LeftJoin=0`, `RightJoin=1`, `InnerJoin=2`, `FullJoin=3`, `CrossJoin=4` |
| `RawQueryHelper.h` | `RawQuery::Dialect` (scoped) | `PostgreSQL=0`, `MariaDB=1`, `SQLite=2` |
| `Result.h` | `QueryState` (unsigned int) | `UndefinedQuery=0`, `QuerySuccess=1`, `QueryFailed=2`, `QueryExecuting=3`, `NoResultQuery=4` |

### Query builders

`AbstractLazy` is abstract, with implicit default and copy construction, a
virtual default destructor and `operator=(const AbstractLazy&) -> AbstractLazy&`.
It starts with `UNDEFINED` and empty state.

| Public member group | Signatures and results |
| --- | --- |
| Subscripts | `operator[]` takes a const reference to each selector. `Query` returns `S&`, `S` returns `V&`, `Filters` returns `FilteringAbstractLazy&`, `NestedWhere` returns `WhereFilter&`, `Having` returns `HavingFilter&`, `Primary_Key` returns `S&`, `Unique_Keys` returns `Vec<S>&`, `Count` returns `std::list<V>&`. All are mutable. |
| Streams | `operator<<(const S&)` and `operator<<(const std::pair<V,V>&)` return `AbstractLazy&`. |
| Identity and values | `setTableName(const S&)` (legacy alias `setTabeName(const S&)`), `setQueryType(Query)`, `setProperty(S,V)` return void. |
| Property overloads | `setProperties(const Vec<S>&)`, `setProperties(IL<std::pair<V,V>>)`, `setProperties(IL<Row>)`, `setProperties(const Batch&)` return void. Constrained templates add `IL<T>` for `T=const char*` and `IL<T[N]>` for `N=2` with `T` equal to `const char*`, `S` or `V`. |
| Conditions and controls | `setNestedWhere(WhereFilter)`, `setNestedHaving(HavingFilter)`, `setPrimaryKey(const S&)`, `setUniqueKeys(const IL<S>&)`, `setCountType(IL<V>)`, `enableDistinctSelect(bool=true)` return void. |
| Snapshots | `tableName()` (legacy alias `tabeName()`) and `primaryKey()` return `S`, `properties()` returns `Row`, `batchProperties()` returns `Batch`, `whereFilter()` returns `WhereFilter`, `havingFilter()` returns `HavingFilter`, `queryType()` returns `Query`, `uniqueKeys()` returns `Vec<S>`. Pure virtual `getFilter()` returns `const FilteringAbstractLazy&`. |
| Generation | Virtual `queryString()` and `query_with_trim_consecutive_spaces()` return `S`. Virtual `buildParameterized()` returns `ParameterizedQuery`. Static `trim_consecutive_spaces(S&)` modifies text in place and returns void. The historical render aliases preserve whitespace. |

`MariadbLazy`, `PostgreLazy`, `SqliteLazy` and `LazyOrm` derive publicly from
`AbstractLazy`. Each has default construction, implicit construction from
`const AbstractLazy&`, implicit copy construction, and void assignment from
`const AbstractLazy&` or `const Self&`. Each overrides `getFilter()`. The
concrete dialects also have `(const S&, const Query&)`, override
`buildParameterized()` and expose void `setFilter(DialectFilteringLazy)` and
`appendFilter(const Filters&, V)`. They inherit regular rendering.

`LazyOrm` has `queryString(const DBMS_TYPE&) -> S` and
`buildParameterized(const DBMS_TYPE&) -> ParameterizedQuery`. Its no-argument
`queryString()` override is protected. The DBMS overload hides the base
no-argument parameter builder. Through the base, both no-argument paths return
empty results for the generic builder. Its `appendFilter` override is protected.
`ParameterizedQuery.h` defines the aggregate `ParameterizedQuery` with owning
members `S sql` and `Vec<V> params`. Empty SQL signals failure. A successful
query may have zero parameters.

### Filtering and conditions

`FilteringAbstractLazy` is abstract with default and copy construction,
virtual default destruction and `operator=(const FilteringAbstractLazy&)`
returning a base reference. Its other public operations are as follows.

- `operator[](const Filters&) -> FilteringAbstractLazy&` reserves a clause.
  `operator=(const FilterVariant&)` returns void and consumes that reservation.
- Void `setFilterForReserved` takes `const FilterVariant&` or
  `const IL<std::pair<Filters,FilterVariant>>&`. Void `setFilter` takes
  `IL<FilterVariant>`, `(const Filters&, IL<FilterVariant>)` or
  `(const Filters&, FilterVariant)`.
- Void `appendFilter(const Filters&, V&)` requires a mutable lvalue.
  `setDESC(bool=true)` and `setASC(bool=true)` return void.
- `reservedFilter()` returns `Filters`. `limitConditions()`, `orderConditions()`
  and `groupConditions()` return `FilterVariant` copies. `orderByString()` and
  `groupByString()` return `S`. The non-const compatibility method
  `filter_conditions_with_trim_consecutive_spaces()` returns `S`.

`MariadbFilteringLazy`, `PostgreFilteringLazy` and `SqliteFilteringLazy`
virtually inherit `FilteringAbstractLazy`. `FilteringLazy` inherits all three,
sharing one virtual base. All four have default construction, implicit
construction and void assignment from `const FilteringAbstractLazy&`, plus
ordinary same-type copies. They promote `orderbyString()`, `limitString()`
and `groupString()` to public const overrides returning `S`. Generic rendering
returns empty strings until conversion. Derived assignments hide direct
`FilterVariant` assignment, which is available through the subscript result.

`FilterVariant` publicly inherits `std::variant<V,Vec<V>>` and its constructors,
adds default and `Vec<V>` construction, `empty() -> bool`, `append(V&) -> void`
and `toDbVariants() -> Vec<V>`. The default scalar contains a monostate.

`WhereFilter` has a virtual destructor and implicit copy construction. Write
`Token` for `std::variant<Vec<V>,V>` and `W` for `WhereFilter`.

- Constructors take no arguments, `S`, `V`, `IL<W>`, `IL<Token>`, `Vec<V>` or
  `Vec<W>`. Constrained templates accept `IL<S>` or `IL<V>` and explicitly
  accept `char*` or `const char*` for direct raw construction.
- `operator=(const W&) -> void` appends. `operator==(const W&) const -> bool`
  compares tree structure. `nestedWhereFilters()` returns `const Vec<W>&` and
  `nestedDbVariant()` returns `const Vec<Vec<V>>&`. `empty()` returns bool and
  `toString()` returns `S`.
- Void `append` takes `Vec<V>`, `IL<Token>` or `Vec<W>`. Void
  `setWhereFilterVector(Vec<W>)` replaces the tree, including clearing it.

`HavingFilter` derives from `WhereFilter`, inherits its constructors (except copy
and move), and changes the clause prefix. Its implicitly declared
`operator=(const HavingFilter&) -> HavingFilter&` appends via the base assignment
operator and hides `WhereFilter::operator=(const WhereFilter&) -> void`, so
direct `hf = WhereFilter(...)` does not compile while `wf = HavingFilter(...)`
slices to `const WhereFilter&`. `WhereFilterPostgre` derives from `WhereFilter`
and supplies default and implicit `const WhereFilter&` construction, overriding
identifier rendering privately; its implicit assignment operator likewise returns
`WhereFilterPostgre&` and hides the base `void` assignment. Query-level
PostgreSQL HAVING also uses double quotes.

### Joins and transactions

`JoinAbstract.h` defines `Joined` with public `JoinRole joinRole`, `LazyOrm
joinedOne`, `S joinedColumn`, `S primaryColumn` and a constructor taking const
references in that order. `JoinAbstract` has default and copy construction,
virtual default destruction, and assignment from `const JoinAbstract&` returning
`JoinAbstract&`. Its mutable subscripts take `const enum Primary&` or
`const enum Joins&`, returning `LazyOrm&` or `Vec<Joined>&`. `primaryOne()`
returns `const LazyOrm&`. Pure virtual `propertiesToJoinedString(const LazyOrm&)`,
`joinedToString(const Joined&)` and `queryString()` return `S`, as does
`query_with_trim_consecutive_spaces()`. `JoinMariadb` derives publicly, has
default construction and overrides the three virtual renderers.

`Transaction` has default, copy and `IL<LazyOrm>` construction, virtual default
destruction, and assignment from `const Transaction&` returning `Transaction&`.
`append(LazyOrm)` returns void. `queries()` returns `Vec<LazyOrm>` by value.
Pure virtual `queryString()` and `queryStringWithoutBegining()` return `S`.
The non-const `query_with_trim_consecutive_spaces()` returns `S`.

`TransactionMariadb`, `TransactionPostgre`, `TransactionSqlite` and
`LazyTransaction` publicly derive from `Transaction`, have default and
`IL<LazyOrm>` construction, ordinary copies and both virtual overrides. The
three dialect classes add implicit construction and void assignment from
`const Transaction&`. `LazyTransaction` adds const overloads of all three
rendering names taking `const DBMS_TYPE&`, hiding the base trim alias, and its
implicit copy assignment hides `Transaction::operator=(const Transaction&)`. Its
no-argument overrides return empty strings. Empty dialect transactions emit
wrappers, and the body-only method returns an empty string. An invalid child
fails the entire render. Transactions and joins generate regular SQL only.

### Installed implementation helpers

`RawQueryHelper.h` exposes the following in `LazyOrm::RawQuery` in addition to
`Dialect`. These support both raw renderers. Applications select `RAW_QUERY`.

- `PlaceholderToken` contains `size_t position`, `size_t length`, `bool numbered`
  and `unsigned long long index`. `ScanResult` contains `Vec<PlaceholderToken>
  tokens` and `bool valid=true`. `ResolvedParameter` contains `V value` and
  `bool fromShorthand=false`.
- `scan(const S&, Dialect) -> ScanResult`, `resolveParameters(const Row&,
  const std::set<V>&) -> Vec<ResolvedParameter>`, `renderParameter(const
  ResolvedParameter&) -> S`.
- `numberedContractSatisfied(const ScanResult&, size_t)` and
  `positionalContractSatisfied(const ScanResult&, size_t)` return bool.

The protected query renderers, `getCurrentFilters`, composition and bulk
validators, `parameterizedQuery`, dialect hooks, filter condition setters and
join assembly helpers support implementation and subclassing. Public
`ParameterDialect` belongs to that layer. The join renderers are also public
extension points. The two headers under `src/` are internal.

### Values and results from lazy-variant

`DbVariant.h` defines `ByteType` (`std::byte` when available, otherwise
`uint8_t`), `BlobType = Vec<ByteType>`, and `pair = std::pair<S,V>`. The
numeric aliases are `std::variant` specializations. `UnsignedIntegerVariant`
contains the unsigned forms of `short`, `int`, `long`, `long long`.
`SignedIntegerVariant` contains the corresponding signed forms.
`SignedFloatingPointVariant` contains `float`, `double`, `long double`.

`DbListType` in the same header has default and `Vec<V>` construction,
`size() -> size_t`, `empty() -> bool`, `at(size_t) -> const V&`, `begin()` and
`end()` returning `Vec<V>::const_iterator`, and const `operator<` and
`operator==` taking `const DbListType&` and returning bool. `DbList.h` defines
`DbList` as a `DbVariant` subclass with default and `IL<V>` construction and
void `setList(Vec<V>)`.

`DbVariant::Base` is its public `std::variant` base with alternatives in order
`std::monostate`, `S`, `UnsignedIntegerVariant`, `SignedIntegerVariant`,
`SignedFloatingPointVariant`, `bool`, `BlobType`, `DbListType`. It inherits
variant constructors. Both public variant subclasses retain `index`,
`valueless_by_exception`, `emplace` and `swap` from their bases.

| DbVariant group | Public operations |
| --- | --- |
| Conversion | `typeName()`, `toString()`, `toLowerString()`, `toUpperString()`, `trim()` return `S`. `toULongLong()`, `toLongLong()`, `toLongDouble()`, `toBool()`, `toBlob()`, `toList()` return the named value types. |
| Inspection | `isBlob()`, `isList()`, `contains(S)`, `startsWith(S,bool=true)`, `isUpdate()`, `isNumeric()` return bool. `length()` returns `const size_t`. `getFiltersToStringMap()` returns `const std::map<S,Filters>`. Non-const `isMonostate()` and `empty()` return bool. |
| Formatting | `setQuote()`, `setBackTick()`, `setDoubleQuote()`, `toCleanString()` return `S`. Static `as(const S&,const S&)` returns `const S`. |
| Mutation | `set(V) -> V&`, `alterStringToBestMatchType() -> V`, `alterStringToNumber() -> V`. |
| Equality | Non-const `operator==` returns bool for `std::monostate`, `S`, `const char*`, `unsigned long long`, `long long`, `long double`, `bool` or `BlobType`. Use the exact numeric type to avoid competing conversions. |

With `DEBUG_MODE` the dependency also exposes conversion internals. These
include `toUnsignedIntegerVariant`, `isUnsignedIntegerVariant`,
`toUnsignedInteger`, `toSignedIntegerVariant`, `isSignedIntegerVariant`,
`toSignedInteger`, `toSignedFloatingPointVariant`, `isSignedFloatingPointVariant`,
`toSignedFloatingPoint`, `can_UInt_Fit_Int`, `can_UInt_Fit_Float`,
`can_Int_Fit_UInt`, `can_Int_Fit_Float`, `can_Float_Fit_Int`,
`can_Float_Fit_UInt`, `toFixedString` and `isScientific` (each taking either
`long double` or `const S&`), `safeStringToLL`, `safeStringToULL`,
`safeStringToLD`, `parseExact<T>` and `escapeSingleQuotes`. Normal consumer
builds keep these private.

`Result` publicly derives from `std::vector<ResultRow>`. `ResultRow` publicly
derives from `std::unordered_map<uint,V>`. Both retain the standard container
types, constructors, iterators, capacity and unhidden modifiers. Both have
default and copy constructors, copy assignment returning `Self&`, move
construction and assignment, `swap(Self&) noexcept`, base `swap`, and const
`toString()` and `toIndentedString()` returning `S`. These container and
variant types have nonvirtual destructors.

| Type | Additional public members and overloads |
| --- | --- |
| `Result` state | `queryState() -> QueryState`, `hasError() -> bool`, `errorMessage() -> S`, `affectedRows() -> size_t`, `insertId() -> unsigned long long`. Void `setQueryState(QueryState)`, `setError(S)`, `setAffectedRows(size_t)`, `setInsertId(unsigned long long)`. |
| `Result` schema | `columnNames() -> Vec<S>`, `columnName(size_t) -> S`, `columnsSize() -> size_t`. Void `setColumnNames` takes `const Vec<S>&` or `std::shared_ptr<Vec<S>>`. |
| `Result` access | `operator[](size_t)` and `at(size_t)` return mutable or const row references according to the receiver. Non-const `value(unsigned long long)` returns a copy, empty if missing. |
| `Result` mutation | With `R=ResultRow`, void `resize(size_t)` or `resize(size_t,const R&)`, `push_back(const R&)` or `push_back(R&&)`, `assign(size_t,const R&)`, `assign(first,last)` or `assign(IL<R>)`. `insert` takes a const iterator position then `const R&`, `R&&`, count and `const R&`, an input iterator pair or `IL<R>`. It returns an iterator. Both range methods require input iterators. `emplace(position,args...)` returns an iterator and `emplace_back(args...)` returns `R&`. |
| `ResultRow` | `value(S,V={})`, `operator[](S)`, `at(unsigned long long)` and `value(unsigned long long)` are const and return `V` copies. Void `insert(S,V)` replaces a named cell. Void `setColumnNamesPtr(std::shared_ptr<Vec<S>>)` shares a schema. |

`ResultRow` hides numeric map subscripting, base `at`, and base `insert`. Use
`row.at(0)` or `row.value(0)` for a numeric index (both are const, return a
`DbVariant` copy, and return monostate when missing). `row[0]` can select a
null string pointer conversion. Missing named cells yield monostate or the
supplied fallback. `Result::at` throws on a missing row. Results store
caller-supplied state independently of errors.
Copies share the schema and own their cells. Result moves can allocate and
reset the source. Row moves are nonthrowing and retain shared schema ownership
in the source. Base container operations can bypass schema handling.

## Findings and migration

### High impact

- **Fixed discarded bulk restrictions.** A two-row `BULK_UPDATE` with `LIMIT 1`
  previously generated an update covering both rows. The staging implementation
  has no semantics for LIMIT, ORDER BY or GROUP BY. Both renderers now reject
  nonempty instances just as they reject HAVING. A transaction containing such
  a query also fails generation. Keeping the former success result would still
  discard user intent. Select the batch in advance, express supported target
  restrictions in WHERE, or clear stale clauses with `q[clause] = FilterVariant{}`.

### Medium impact

- **Fixed ambiguous object and array construction.** Two literal keys could
  match a range constructor. Homogeneous key/value pairs could also look like
  maps. Runtime string or variant conditions could match both nested filters
  and tokens. Narrow templates disambiguate these cases, preserving the typed
  overloads, mixed-value pairs and batches. Direct C-string condition construction
  is explicit to keep nested literals on the token path. A null pointer passed
  as direct condition text or a key to the new C-string overloads throws
  `std::invalid_argument`. For a C-string pair a null value becomes monostate.
- **Fixed raw parameter loss.** With RAW_QUERY selected, `COUNT(...)` supplied
  via a stream or setter now stays in the parameter map. It used to populate
  SELECT counts, causing missing parameters or unintended success with no
  placeholders. Set the operation before supplying raw data. Previously
  collected count projections are still retained across operation changes.
- **Fixed singleton pagination.** An array containing one comma string bypassed
  splitting and validation, producing invalid PostgreSQL LIMIT syntax and
  missing binds. It now follows the scalar path. Check the updated parameter
  count if binding manually. Prefer `{{count, offset}}` across dialects.
- **Fixed ignored named directions.** `setFilter({"ORDERBY_DESC", "id"})`
  and its ASC counterpart now respect the names published by `DbVariant`.
  Code using these previously ignored names now sets the requested ordering.
- **Retained composition limits.** Only MariaDB has a join builder. It uses
  table names and property projections, ignores child filters and count state,
  and lacks public join filtering, self-join aliases, FULL JOIN and parameterized
  rendering. Adding those facilities would extend the ORM. Transactions also
  offer no parameter collection. Callers supply complete raw statements.
- **Retained conversion ambiguities.** Mixed runtime `S` and `V` conditions may
  still need `WhereFilter(Vec<V>{column, value})`. For ambiguous mixed property
  arrays use explicit `std::pair<V,V>` elements. For an empty batch use a typed
  `Batch{}`. A broad initializer-list overload competes with valid nested forms.
  Use `DbVariant{}` for an unambiguous SQL NULL across element types.

### Lower impact and intentional contracts

- **Corrected examples** for COUNT arguments, HAVING expressions, NULL, mutation
  restrictions, transactions, raw scanning, clause whitespace and target linking.
  Existing tests explicitly expect legacy COUNT alias placement inside the
  aggregate. Use simple arguments or an explicit expression when an alias is
  needed. The builder does not validate the SQL meaning of these expressions.
- **Kept state and source contracts.** Changing operation retains all stored
  state. Assignment between builders replaces state while preserving the
  destination dialect. Rvalues can use copy operations, particularly for query
  builders with user-declared copy assignment. Do not assume an emptied source.
  Direct WHERE and HAVING assignment appends. Use `setWhereFilterVector({})`
  to clear. Subscripts return borrowed references and can mutate state on
  lookup. Reacquire references after replacing the owner or growing a vector.
  The getters documented as copies avoid those side effects.
- **Kept naming and types.** Legacy spellings, void derived assignments,
  distinct DBMS enums, non-const compatibility renderers, mutable append
  arguments and dependency-owned const limitations remain. Changing signatures
  or adding overloaded const aliases can invalidate member-pointer expressions.
  The dependency's `uint` spelling also depends on platform headers.
- **Kept dialect and data semantics.** See the [operation matrix](api.md#database-specific-classes).
  PostgreSQL uses double quotes and `$N`, MariaDB and SQLite generally use
  backticks and `?`. SQLite regular `INSERT_IGNORE` uses double quotes while
  parameterized SQLite `INSERT_IGNORE` uses backticks (an intentional
  compatibility difference). MariaDB permits empty INSERT column lists.
  PostgreSQL and SQLite require insertable
  properties and use `UniqueKeys` for upsert targets. MariaDB uses duplicate
  keys. PostgreSQL supports `PrimaryKey` returning for INSERT and INSERT_IGNORE.
  Bulk INSERT checks column alignment. Bulk UPDATE uses a key-matched staging
  table, with JOIN, FROM or correlated subqueries depending on backend.
- **Kept parameter semantics.** Map order determines property positions. Batch
  row order and condition traversal determine later positions. Two-token NULL
  comparisons use IS NULL. Explicit equality keeps its operator. Ordinary
  string sentinels differ from typed staging cells and raw bound parameters.
  IN and NOT IN expand non-empty `DbList` values in list order on both
  regular and parameterized paths. Empty `DbList` values are rejected on
  MariaDB and PostgreSQL (both paths) while SQLite permits generated `IN ()`
  and `NOT IN ()` (both paths). `RAW_QUERY` rejects `DbList` parameters on both
  `queryString()` and `buildParameterized()`.
  MariaDB and SQLite accept numbered raw substitution only on the regular
  path. See the [placeholder contract](api.md#raw_query-parameters).
  `RawQuery::renderParameter(const ResolvedParameter&)` has no dialect parameter
  and retains its legacy `DbVariant::setQuote()` behavior, distinct from
  `AbstractLazy::raw_query()` / `queryString()` and `buildParameterized()`.
- **Phase 8 & 8.1 SQL security & validation hardening.** Regular `queryString()`
  literal escaping routes both `string` and `BlobType` values through `''`
  doubling without backslash escapes or embedded `\0` bytes on all three
  dialects (`'O\'Brien'` assertions were updated to `'O''Brien'`). PostgreSQL
  (`standard_conforming_strings=on`) and SQLite keep `\` literal inside `'...'`.
  On MariaDB, regular `queryString()` SQL additionally rejects `string` values,
  `BlobType` values, and projection aliases containing `\` or `\0` (returning
  empty SQL) so generated literals behave identically under both default
  backslash-escape mode and `NO_BACKSLASH_ESCAPES` without switching to binary
  hex/`CHAR()` values or `CAST` expressions that alter collation/encoding or
  fail in literal-only SQL positions; use `buildParameterized()` to bind
  `string` and `BlobType` values containing `\` or `\0` as `?` parameters
  without altering their contents. Structured queries now validate table names (`table` /
  `schema.table`), PostgreSQL `PrimaryKey` (`RETURNING`), `UniqueKeys`,
  `WHERE`/`HAVING` operators, `BETWEEN ... AND ...` connectives and arities,
  `LIMIT` arithmetic/integer operands, and non-blank `ORDER BY`/`GROUP BY`
  items, escape embedded quote characters inside identifiers and aliases, reject
  `DbList` outside `IN`/`NOT IN`, reject embedded `\0` in identifiers and
  `RAW_QUERY` SQL, and remove `[no']`/`[no`]`/`*` table bypasses in
  `JoinMariadb`. Raw SQL fragments (`RAW_QUERY` text, 1-element `WhereFilter`/
  `HavingFilter`, `[func]`, `[no']`, `[no`]`, and arithmetic/string `LIMIT`
  expressions) remain trusted caller SQL. Parameterization does not make
  caller-supplied raw SQL templates safe automatically.

No existing signature, data member, virtual slot, enum value or base class
was removed or changed. The additional overloads affect overload resolution.
The checks cover source consumers and generated SQL, without certifying binary
compatibility or server execution.
