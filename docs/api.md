# API Reference

See the [public API inventory](public-contract.md) for the complete surface, including inherited methods and compatibility notes.

## Overview

LazyOrm-CPP provides a fluent, type-safe API for building SQL queries. The library follows a lazy evaluation model where queries are built incrementally and only generated when requested.

### Core Classes

| Class | Description |
|-------|-------------|
| `AbstractLazy` | Base abstract class providing common query building functionality |
| `LazyOrm` | Generic ORM class supporting multiple database backends |
| `MariadbLazy` | MariaDB/MySQL specific implementation |
| `PostgreLazy` | PostgreSQL specific implementation |
| `SqliteLazy` | SQLite specific implementation |
| `FilteringLazy` | Filtering operations for generic queries |
| `Transaction` | Abstract base for transaction SQL generators |
| `DbVariant` | Variant type supporting multiple data types |
| `FilterVariant` | Variant for filter conditions |
| `WhereFilter` | WHERE clause builder |
| `HavingFilter` | HAVING clause builder |
| `Result` | Result container for query results |
| `ResultRow` | Single row result container |
| `DbList` | List variant for IN clauses |
| `ParameterizedQuery` | Generated SQL and its ordered, typed parameter values |
| `JoinAbstract` | Abstract base for join query builders |
| `JoinMariadb` | MariaDB join query builder |

Declarations below are in namespace `LazyOrm` unless otherwise stated. `DbVariant`,
`DbList`, `Result`, and `ResultRow` are provided by the `lazyvariant` dependency;
their headers are available through the library's public dependency.

---

## AbstractLazy

Base class providing common query building functionality.

### Methods

#### Table and Query Type

```cpp
void setTableName(const std::string &name);
```
Sets the table name for the query. `setTabeName(const std::string &name)` remains
available as a legacy compatibility alias forwarding to `setTableName()`.

**Example:**
```cpp
LazyOrm::AbstractLazy *lazy = &mariadbLazy;
lazy->setTableName("users");
```

---

```cpp
void setQueryType(LazyOrm::Query queryType);
```
Sets the query type (INSERT, SELECT, UPDATE, DELETE, etc.).

**Example:**
```cpp
lazy->setQueryType(LazyOrm::Query::SELECT);
```

---

```cpp
std::string & operator[](const LazyOrm::Query &queryType);
```
Sets both query type and table name using operator syntax.

**Example:**
```cpp
lazy->operator[](LazyOrm::SELECT) = "users";
```

---

#### Properties

```cpp
void setProperty(const std::string key, const DbVariant value);
```
Sets a single property (column name and value).

**Example:**
```cpp
lazy->setProperty("name", "John");
lazy->setProperty("age", 30);
```

---

```cpp
DbVariant & operator[](const std::string &key);
```
Get or set a property using operator syntax.

**Example:**
```cpp
lazy->operator[]("name") = "John";
LazyOrm::DbVariant name = lazy->operator[]("name");
```

---

```cpp
void setProperties(const std::vector<std::string> &keys);
```
Adds SELECT columns. A flat list of C strings also works, including exactly two
keys. Key/value lists add or replace entries. Rendering visits them in map order.
For homogeneous pairs of C strings, `std::string` or `DbVariant`, the two-element
array overload disambiguates properties from batch rows. Prefer `DbVariant{}`
for NULL. A null C-string key throws `std::invalid_argument` in these overloads.

**Example:**
```cpp
lazy->setProperties({"name", "age", "email"});
```

---

```cpp
AbstractLazy & operator<<(const std::string &key);
```
Stream operator for setting SELECT columns.

**Example:**
```cpp
lazy->operator<<("name") << "age" << "email";
```

---

```cpp
void setProperties(const std::initializer_list<std::pair<DbVariant,DbVariant>> items);
```
Sets multiple properties as key-value pairs.

**Example:**
```cpp
lazy->setProperties({
    {"name", "John"},
    {"age", 30},
    {"email", "john@example.com"}
});
```

---

```cpp
AbstractLazy & operator<<(const std::pair<DbVariant,DbVariant> &key_value);
```
Stream operator for setting properties.

**Example:**
```cpp
lazy->operator<<(LazyOrm::pair{"name", "John"})
      << LazyOrm::pair{"age", 30};
```

---

```cpp
void setProperties(const std::initializer_list<std::map<DbVariant, DbVariant>> list);
void setProperties(const std::list<std::map<DbVariant, LazyOrm::DbVariant>> &list);
```
Sets bulk properties for bulk operations.

**Example:**
```cpp
lazy->setProperties({
    {{"id", "1"}, {"name", "John"}},
    {{"id", "2"}, {"name", "Jane"}}
});
```

---

#### Filters

```cpp
FilteringAbstractLazy& operator[](const LazyOrm::Filters &filter);
```
Access filter by type.

**Example:**
```cpp
auto& orderBy = lazy->operator[](LazyOrm::ORDERBY);
```

---

```cpp
WhereFilter& operator[](const LazyOrm::NestedWhere &nestedWhere);
```
Access WHERE filter.

**Example:**
```cpp
auto& where = lazy->operator[](LazyOrm::WHERE);
where = {{"age", ">", "18"}};
```

---

```cpp
void setNestedWhere(LazyOrm::WhereFilter nestedWhere);
```
Sets nested WHERE conditions.

**Example:**
```cpp
LazyOrm::WhereFilter wf = {{"age", ">", "18"}};
lazy->setNestedWhere(wf);
```

---

```cpp
HavingFilter& operator[](const LazyOrm::Having &nestedHaving);
```
Access HAVING filter.

**Example:**
```cpp
auto& having = lazy->operator[](LazyOrm::Having::HAVING);
having = {{"[func]COUNT(*)", ">", 2}};
```

---

```cpp
void setNestedHaving(LazyOrm::HavingFilter nestedHaving);
```
Sets nested HAVING conditions.

**Example:**
```cpp
LazyOrm::HavingFilter hf = {{"[func]COUNT(*)", ">", 2}};
lazy->setNestedHaving(hf);
```

---

#### Primary Key

```cpp
void setPrimaryKey(const std::string &primaryKey);
```
Sets the primary key column name.

**Example:**
```cpp
lazy->setPrimaryKey("user_id");
```

---

```cpp
std::string & operator[](const LazyOrm::Primary_Key &primaryKey);
```
Sets primary key using operator syntax.

**Example:**
```cpp
lazy->operator[](LazyOrm::PrimaryKey) = "id";
```

---

#### Unique Keys

```cpp
void setUniqueKeys(const std::initializer_list<std::string> &uniqueKeys);
std::vector<std::string> & operator[](const LazyOrm::Unique_Keys &uniqueKeys);
std::vector<std::string> uniqueKeys() const;
```

`setUniqueKeys()` replaces the stored conflict-column list. The subscript returns
a mutable reference to that list, owned by the query builder; `uniqueKeys()`
returns a copy. These methods do not create database constraints.

For PostgreSQL and SQLite `INSERT_UPDATE`, a nonempty list supplies the
`ON CONFLICT (...)` target. The update clause is emitted only when there are also
properties whose keys start with `[update]`. Without both, generation produces
the INSERT without an upsert clause. MariaDB uses `ON DUPLICATE KEY UPDATE` and
does not use this list to select a conflict target.

**Example:**
```cpp
LazyOrm::PostgreLazy upsert("users", LazyOrm::INSERT_UPDATE);
upsert["email"] = "john@example.com";
upsert["name"] = "John";
upsert["[update]name"] = "Jane";
upsert.setUniqueKeys({"email"});
// Equivalent: upsert[LazyOrm::UniqueKeys] = {"email"};
std::vector<std::string> keys = upsert.uniqueKeys();
```

---

#### Count

```cpp
void setCountType(std::initializer_list<DbVariant> countFields);
```
Replaces the list of COUNT arguments for SELECT. Use `"*"`, a column name or
`"[DISTINCT]column"`. The builder supplies the surrounding `COUNT(...)`.

**Example:**
```cpp
lazy->setCountType({"*", "name", "[DISTINCT]age"});
```

---

```cpp
std::list<DbVariant> & operator[](const LazyOrm::Count &count);
```
Access COUNT fields.

**Example:**
```cpp
auto& counts = lazy->operator[](LazyOrm::COUNT_PROPS);
counts = {"*", "name"};
```

---

#### Distinct

```cpp
void enableDistinctSelect(bool distinct=true);
```
Enables or disables DISTINCT in SELECT queries.

**Example:**
```cpp
lazy->enableDistinctSelect(true);
```

---

#### Getters

```cpp
std::string tableName() const;
```
Gets the table name. `tabeName() const` remains available as a legacy
compatibility alias forwarding to `tableName()`.

---

```cpp
std::map<DbVariant, DbVariant> properties() const;
```
Gets all ordinary properties by value. Key-only entries have an empty string
value. This snapshot does not carry the raw parameter shorthand flags.

---

```cpp
std::list<std::map<DbVariant, DbVariant>> batchProperties() const;
```
Gets batch properties for bulk operations.

---

```cpp
WhereFilter whereFilter() const;
```
Gets WHERE filter.

---

```cpp
HavingFilter havingFilter() const;
```
Gets HAVING filter.

---

```cpp
Query queryType() const;
```
Gets query type.

---

```cpp
virtual const FilteringAbstractLazy& getFilter() const = 0;
```
Gets filter object (pure virtual).

---

```cpp
std::string primaryKey() const;
```
Gets primary key.

---

#### Query Generation

```cpp
virtual std::string queryString() const;
```
Generates the SQL query string.

The query builder only generates SQL; it does not execute it. The regular
`AbstractLazy` getters above return copies, except `getFilter()`, which returns a
const reference owned by the builder. Subscript overloads return mutable
references to builder-owned state and must not outlive the builder.

The public `static const char *version` points to the build's version string.

Changing the query type keeps the table, properties, batch, keys, counts and
filters. Assign a default builder for a fresh query. Copying a builder copies
its condition trees and parameter values. Assignment replaces them atomically
with respect to allocation failure. Self-assignment preserves references.
Reacquire property references after assignment. Adding other map keys preserves
existing property references. Vector growth can invalidate element references,
including nested conditions. Keep the owning filter copy alive when taking
references from `whereFilter()` or `havingFilter()`.

Invalid composition and unsupported query types or dialects fail closed and
return empty SQL (`""` from `queryString()`, or `{}` with empty `sql` and
`params` from `buildParameterized()`). Callers should check `!sql.empty()`
before executing generated SQL; a valid parameterized query may legitimately have
`params.empty()`. Generic `LazyOrm` also returns empty SQL through the
no-argument virtual method on `AbstractLazy`. Generation leaves inputs intact.
Allocation failures can throw. A single property and its shorthand flag change
together. Replacing a batch or transaction stages the whole collection.
Incremental multi-item setters and filter appends provide the basic guarantee
and may retain earlier items after an exception. Mutable access through
`operator[]` takes effect before any subsequent assignment through the returned
reference.

**Example:**
```cpp
std::string sql = lazy->queryString();
```

---

```cpp
virtual ParameterizedQuery buildParameterized() const;
```

Returns SQL with placeholders and a separate parameter collection by value. The
base implementation returns an empty `ParameterizedQuery`; `MariadbLazy`,
`PostgreLazy`, and `SqliteLazy` override it for their dialects. Calls through an
`AbstractLazy` pointer or reference dispatch to the concrete override. The
generic `LazyOrm` class requires its DBMS-taking overload, documented below.

See [ParameterizedQuery](#parameterizedquery) for placeholder rules, parameter
ordering, raw-query restrictions, and failure behavior.

**Example:**
```cpp
LazyOrm::PostgreLazy query("users", LazyOrm::SELECT);
query << "id" << "name";
query[LazyOrm::WHERE] = {{"age", ">=", 18}};
const LazyOrm::AbstractLazy &builder = query;
LazyOrm::ParameterizedQuery parameterized = builder.buildParameterized();
// parameterized.sql: SELECT "id","name" FROM users WHERE ("age" >= $1) ;
// parameterized.params: {18}
```

---

```cpp
static void trim_consecutive_spaces(std::string& str);
```
Collapses consecutive ASCII spaces in place. This utility does not parse SQL and
also changes spaces inside literals and comments; do not apply it to SQL whose
whitespace must be preserved.

**Example:**
```cpp
std::string sql = "SELECT  *  FROM  users";
LazyOrm::AbstractLazy::trim_consecutive_spaces(sql);
// sql becomes "SELECT * FROM users"
```

---

```cpp
virtual std::string query_with_trim_consecutive_spaces() const;
```
Compatibility alias for `queryString()`. It preserves SQL whitespace despite its
historical name.

**Example:**
```cpp
std::string sql = lazy->query_with_trim_consecutive_spaces();
```

---

## LazyOrm

Generic ORM class supporting multiple database backends.

### Methods

#### Query Generation

```cpp
std::string queryString(const DBMS_TYPE &dbms) const;
```
Generates query for specific database type.

**Example:**
```cpp
LazyOrm::LazyOrm lazyOrm;
lazyOrm[LazyOrm::INSERT] = "users";
lazyOrm["name"] = "John";

// Generate for different databases
std::string mariaSql = lazyOrm.queryString(LazyOrm::LazyOrm::DBMS_TYPE::MariaDB);
std::string pgSql = lazyOrm.queryString(LazyOrm::LazyOrm::DBMS_TYPE::Postgres);
std::string sqliteSql = lazyOrm.queryString(LazyOrm::LazyOrm::DBMS_TYPE::Sqlite3);
```

---

```cpp
ParameterizedQuery buildParameterized(const DBMS_TYPE &dbms) const;
```

Copies the stored query state into the selected backend builder and returns its
parameterized SQL. It does not change the original builder or execute SQL.
Unsupported enum values return an empty `ParameterizedQuery`. Use this overload
to choose the dialect; `LazyOrm` has no default parameterized dialect. Its
DBMS-taking overload hides the no-argument base method, whose implementation
returns an empty result if called explicitly through `AbstractLazy`.

**Example:**
```cpp
LazyOrm::LazyOrm query;
query[LazyOrm::SELECT] = "users";
query << "id";
query[LazyOrm::WHERE] = {{"id", "=", 7}};
auto parameterized = query.buildParameterized(LazyOrm::LazyOrm::Postgres);
// parameterized.sql: SELECT "id" FROM users WHERE ("id" = $1) ;
// parameterized.params: {7}
```

---

#### Copy Operations

```cpp
LazyOrm(const AbstractLazy& abstractLaz);
void operator=(const AbstractLazy& abstractLaz);
void operator=(const LazyOrm& other);
```
Copy constructor and assignment operator.

Assignment copies only dialect-independent query state (query type, table
name, properties, batch properties, primary key, unique keys, count fields,
WHERE/HAVING filters, and LIMIT/ORDER BY/GROUP BY conditions). Cross-dialect
assignment is supported: the destination object keeps its own dialect and
renders the copied state with its own SQL syntax.

**Example:**
```cpp
LazyOrm::MariadbLazy mariaLazy;
mariaLazy[LazyOrm::INSERT] = "users";

LazyOrm::LazyOrm lazyOrm(mariaLazy);
```

---

### Types

#### DBMS_TYPE

```cpp
enum DBMS_TYPE : unsigned int {
    Postgres = 0,
    MariaDB,
    Sqlite3
};
```

Supported database management systems.

---

## ParameterizedQuery

Declared in `ParameterizedQuery.h`:

```cpp
struct ParameterizedQuery
{
    std::string sql;
    std::vector<DbVariant> params;
};
```

The result owns both members. It remains usable after the source builder is
changed or destroyed. Pass `sql` and the corresponding values to your database
client; LazyOrm-CPP does not bind values, prepare statements, or execute queries.
The client's binding API determines any additional lifetime requirements.

- PostgreSQL SQL uses `$1`, `$2`, etc.; MariaDB and SQLite SQL use positional `?`.
- In structured queries, parameters follow SQL placeholder order. Properties are
  traversed in `std::map` key order, not insertion order. Batch values are visited
  row by row, in each row's map order; filter and pagination values follow their
  SQL clauses.
- `params` contains `DbVariant` values rather than quoted SQL strings. Ordinary
  structured queries retain the legacy string sentinels: case-insensitive
  `"null"`, `"true"`, and `"false"` become null/boolean operands. `BULK_UPDATE`
  retains typed string cells, and `RAW_QUERY` retains the supplied values.
- In structured queries, raw condition fragments, `[func]` expressions,
  explicit `[no']` / ``[no`]`` SQL fragments, and arithmetic/string `LIMIT`
  expressions (validated for allowed arithmetic characters without SQL comments)
  are not bound and must come from trusted caller code. By contrast, ordinary
  scalar values are validated/escaped on `queryString()` and bound as parameters
  on `buildParameterized()`. Table names (`table` or `schema.table`),
  PostgreSQL `PrimaryKey` (`RETURNING`), `WHERE`/`HAVING` comparison operators
  and `BETWEEN ... AND ...` connectives, and `LIMIT` expressions are
  structurally validated; embedded quote delimiters in quoted identifiers are
  escaped, and write-column keys (`INSERT`, `UPDATE`, `BULK_INSERT`,
  `UniqueKeys`) are always quoted as identifiers rather than unquoted via raw
  markers. `RAW_QUERY` SQL text is trusted caller SQL (parameterization does not
  make caller-supplied SQL templates safe automatically), while `RAW_QUERY`
  values are always bound, including strings with raw-marker prefixes.
- In regular `queryString()` SQL, both `string` and `BlobType` values are routed
  through literal quoting: all three dialects double `'` to `''` and reject
  embedded `\0` bytes, while PostgreSQL (`standard_conforming_strings = on`)
  and SQLite keep `\` literal inside `'...'`. On MariaDB, regular
  `queryString()` SQL rejects `string` values, `BlobType` values, and
  projection aliases containing `\` or embedded `\0` bytes (returning empty
  SQL) to avoid SQL-mode-dependent literal interpretation (`NO_BACKSLASH_ESCAPES`)
  and unintended binary/collation or encoding semantic changes from
  hex/`CHAR()`/`CAST` alternatives (which also fail in literal-only SQL
  positions); use `buildParameterized()` to bind `string` and `BlobType`
  values containing `\` or `\0` safely as `?` parameters without altering
  their contents.
- Invalid query composition, rejected bulk input, an unsupported query type, or
  an invalid raw-placeholder contract returns `{}`: empty `sql` and `params`.
  Check `sql.empty()` before execution. No separate error message is provided.
  A valid query can have no parameters, so `params.empty()` alone is not an error.
- `BULK_UPDATE` generates multiple statements; a single driver prepare call may
  not accept that SQL. The caller must use a suitable execution/binding strategy.

### RAW_QUERY parameters

For `RAW_QUERY`, `sql` is returned unchanged. Parameters come from the property
map in ascending key order (lexicographic for string keys). Explicit key/value
entries contribute their values, including empty strings. Key-only shorthand
(`<< "value"` or `setProperties(vector<string>)`) contributes the keys themselves.
Choose `RAW_QUERY` before adding parameters so `COUNT(...)` is treated as a
literal key or shorthand value. Mutable property lookup clears shorthand status.

PostgreSQL requires numbered placeholders with every index from 1 through
`params.size()` referenced at least once; repeats and out-of-order references are
allowed. PostgreSQL `?` is treated as an operator. MariaDB and SQLite require
exactly one positional `?` per value and reject numbered `$N` placeholders on the
parameterized path, even though the regular substitution path accepts `$N`.
Placeholder-like text in literals, quoted identifiers, and comments is ignored
according to the backend's scanner rules. (On MariaDB, `RawQuery::scan()`
assumes the default SQL mode with `ANSI_QUOTES` disabled.) Malformed placeholder
tokens, missing values, extra values, and `DbList` parameters (rejected by both
`queryString()` and `buildParameterized()` because `RAW_QUERY` does not expand
list placeholders) return an empty result.
SQLite `?NNN` slots are rejected on both paths. An unknown scanner dialect,
blank SQL or an unterminated quoted token makes `RawQuery::scan().valid` false.
Unclosed block comments are rejected except on SQLite, which permits EOF.

```cpp
LazyOrm::PostgreLazy raw;
raw[LazyOrm::RAW_QUERY] = "SELECT $2, $1, $2;";
raw["a"] = 7;
raw["b"] = "hello";
auto parameterized = raw.buildParameterized();
// parameterized.sql: SELECT $2, $1, $2;
// parameterized.params: {7, "hello"}
```

### Exposed implementation helpers

`RawQueryHelper.h` is installed as a public header by CMake, so its
`LazyOrm::RawQuery` scanner, parameter-resolution helpers, and supporting types
are accessible to consumers. They support the query builders' implementation;
they are not a separate consumer query-building or SQL-validation API. Use
`RAW_QUERY` with `queryString()` or `buildParameterized()` for application code.
In particular, the legacy `RawQuery::renderParameter(const ResolvedParameter&)`
helper has no dialect parameter and retains `DbVariant::setQuote()` behavior
(including `\'` escaping), unlike `AbstractLazy::raw_query()` / `queryString()`
(dialect-aware literal quoting) and `buildParameterized()` (native bound
parameters).

`AbstractLazy::ParameterDialect` is likewise publicly declared:

```cpp
enum class ParameterDialect
{
    PostgreSQL,
    MariaDB,
    SQLite
};
```

It is used by the parameter builder and protected implementation hooks such as
`parameterizedQuery()` and `rawQueryDialect()`. It is not a dialect argument to
the consumer-facing generation methods. Choose a concrete backend class or
`LazyOrm::DBMS_TYPE` instead. Public exposure of these helpers does not establish
an additional application-facing contract.

---

## Database-Specific Classes

Each concrete builder also accepts `const AbstractLazy&` for construction and
assignment. Its `setFilter()` copies the corresponding dialect filter by value.
`appendFilter(const Filters&, DbVariant)` extends a clause without replacing
the other clauses. Both renderers apply the same composition checks.

| Operation | MariaDB | PostgreSQL | SQLite |
| --- | --- | --- | --- |
| SELECT / SELECT DISTINCT | WHERE, GROUP BY, HAVING, ORDER BY, LIMIT | Same | Same |
| UPDATE / DELETE | WHERE, ORDER BY, single LIMIT | WHERE only | WHERE, optional LIMIT with offset. ORDER BY requires LIMIT and the SQLite extension |
| BULK_UPDATE | WHERE only | WHERE only | WHERE only |
| COUNT / CONTAINS | Only WHERE affects the result | Same | Same |
| INSERT family and BULK_INSERT | Filters ignored | Filters ignored | Filters ignored |

Unsupported nonempty clauses on UPDATE, DELETE and BULK_UPDATE return empty SQL.
SQLite needs `SQLITE_ENABLE_UPDATE_DELETE_LIMIT` for limited mutations.

### MariadbLazy

MariaDB/MySQL specific implementation.

#### Constructor

```cpp
MariadbLazy();
MariadbLazy(const std::string &table, const Query &queryType);
```

**Example:**
```cpp
LazyOrm::MariadbLazy lazyOrm;
lazyOrm[LazyOrm::INSERT] = "users";

// Equivalent constructor form
LazyOrm::MariadbLazy other("users", LazyOrm::INSERT);
```

`MariadbLazy` also provides
`ParameterizedQuery buildParameterized() const override;`, using `?`
placeholders. It inherits the other common query-building methods from
`AbstractLazy`.

---

### PostgreLazy

PostgreSQL specific implementation.

#### Constructor

```cpp
PostgreLazy();
PostgreLazy(const std::string &table, const Query &queryType);
```

**Example:**
```cpp
LazyOrm::PostgreLazy lazyOrm;
lazyOrm[LazyOrm::INSERT] = "users";
```

`PostgreLazy` also provides
`ParameterizedQuery buildParameterized() const override;`, using numbered
`$N` placeholders. It inherits the other common query-building methods from
`AbstractLazy`.

---

### SqliteLazy

SQLite specific implementation.

#### Constructor

```cpp
SqliteLazy();
SqliteLazy(const std::string &table, const Query &queryType);
```

**Example:**
```cpp
LazyOrm::SqliteLazy lazyOrm;
lazyOrm[LazyOrm::INSERT] = "users";
```

`SqliteLazy` also provides
`ParameterizedQuery buildParameterized() const override;`, using `?`
placeholders. It inherits the other common query-building methods from
`AbstractLazy`.

As an intentional compatibility contract, regular SQLite `INSERT_IGNORE`
(`queryString()`) uses double-quoted identifiers (`"..."`), whereas
parameterized SQLite `INSERT_IGNORE` (`buildParameterized()`) and other SQLite
write operations use backtick-quoted identifiers (`` `...` ``). Both paths
escape their respective identifier delimiter.

---

## FilteringAbstractLazy

Base class for filtering operations.

### Methods

#### Set Filters

```cpp
void setFilterForReserved(const LazyOrm::FilterVariant &variant);
void setFilterForReserved(const std::initializer_list<std::pair<LazyOrm::Filters, LazyOrm::FilterVariant>> &variantList);
void setFilter(std::initializer_list<LazyOrm::FilterVariant> filterVariantList);
void setFilter(const Filters &filter, std::initializer_list<LazyOrm::FilterVariant> filterVariantList);
void setFilter(const Filters &filter, LazyOrm::FilterVariant filterVariant);
void appendFilter(const Filters &filter, DbVariant &value);
```

`setFilter` replaces the selected clause. The name-first form accepts
`orderby`, `orderby_asc`, `orderby_desc`, `groupby` and `limit`, ignoring
case. Unknown names have no effect. A per-column `[ASC]` or `[DESC]` suffix
overrides the common direction. Subscripting reserves a clause on the same
filter object and immediately sets the direction for an order selector.
Assignment of a `FilterVariant` consumes the reservation. Use the const getters
to inspect a clause without changing this state.

Use `query[LazyOrm::LIMIT] = {{count, offset}}` for portable pagination. A
single entry, including a comma string, has the same meaning as a scalar.
`"3,7"` means offset 3 and count 7 on MariaDB and SQLite, count 3 and offset 7
on PostgreSQL. The legacy three-token `{{3, ",", 7}}` uses offset first on
MariaDB only. Numeric arguments are bound in rendered LIMIT/OFFSET order.
Non-integer LIMIT strings are restricted to arithmetic expressions over digits,
whitespace, `+`, `-`, `*`, `/`, `%`, and balanced parentheses (without SQL
comments or keywords); booleans, floats, blobs, lists, and arbitrary SQL text
are rejected.

**Example:**
```cpp
LazyOrm::MariadbFilteringLazy filters;
filters.setFilter(LazyOrm::ORDERBY, {"name", "age"});
filters.setFilter(LazyOrm::LIMIT, "10,10");
```

---

#### Operator Overloads

```cpp
FilteringAbstractLazy& operator[](const LazyOrm::Filters &filter);
void operator=(const LazyOrm::FilterVariant &variant);
```

**Example:**
```cpp
filters[LazyOrm::ORDERBY] = {{"name"}};
filters[LazyOrm::LIMIT] = "10";
```

---

#### Direction

```cpp
void setDESC(bool desc=true);
void setASC(bool asc=true);
```
Sets ORDER BY direction.

**Example:**
```cpp
filters.setDESC();  // DESC
filters.setASC();   // ASC
```

---

#### Getters

```cpp
Filters reservedFilter() const;
FilterVariant limitConditions() const;
FilterVariant orderConditions() const;
FilterVariant groupConditions() const;
```

---

#### Query String

```cpp
std::string filter_conditions_with_trim_consecutive_spaces();
std::string orderByString() const;
std::string groupByString() const;
```

`filter_conditions_with_trim_consecutive_spaces()` is the public compatibility
entry point. The underlying `filter_conditions()` helper is protected.

---

## FilteringLazy

Filtering operations for generic queries.

### Methods

```cpp
std::string orderbyString() const override;
std::string limitString() const override;
std::string groupString() const override;
```

These generic overrides return empty strings; `FilteringLazy` stores
dialect-independent filter state for `LazyOrm`. Choose the backend through
`LazyOrm::queryString(dbms)` or `LazyOrm::buildParameterized(dbms)` to render it.

---

## WhereFilter

WHERE clause builder supporting nested conditions.

### Constructors

```cpp
WhereFilter();
WhereFilter(std::string str);
WhereFilter(DbVariant variant);
// Explicit for C-string pointers (const char* / char*)
template<class T> requires (std::is_same_v<T, const char *> || std::is_same_v<T, char *>)
explicit WhereFilter(T text);
// Homogeneous std::string or DbVariant token lists
template<class T> requires (std::is_same_v<T, std::string> || std::is_same_v<T, DbVariant>)
WhereFilter(std::initializer_list<T> tokens);
WhereFilter(std::initializer_list<WhereFilter> wfs);
WhereFilter(std::initializer_list<std::variant<std::vector<DbVariant>,DbVariant>> variants);
WhereFilter(std::vector<DbVariant> variants);
WhereFilter(std::vector<WhereFilter> wfs);
```

**Examples:**

```cpp
// Simple condition
LazyOrm::WhereFilter wf1 = {{"age", ">", "18"}};

// String condition
LazyOrm::WhereFilter wf2 = {"age > 18"};

// Nested conditions
LazyOrm::WhereFilter wf3 = {
    {
        {"name", "like", "John%"},
        {"OR"},
        {"name", "like", "Jane%"}
    },
    {"AND"},
    {"age", ">", "18"}
};
```

---

### Methods

#### Append

```cpp
void append(std::vector<DbVariant> variants);
void append(std::initializer_list<std::variant<std::vector<DbVariant>,DbVariant>> variants);
void append(std::vector<WhereFilter> wfs);
void setWhereFilterVector(std::vector<WhereFilter> wfs);
```

**Example:**
```cpp
LazyOrm::WhereFilter wf;
wf.append({"age", ">", "18"});
wf.append({"AND"});
wf.append({"name", "like", "John%"});
```

---

#### Query String

```cpp
std::string toString() const;
```

**Example:**
```cpp
LazyOrm::WhereFilter wf = {{"age", ">", "18"}};
std::string whereClause = wf.toString();
// whereClause: " WHERE (`age` > '18') "
```

---

#### Getters

```cpp
bool empty() const;
const std::vector<WhereFilter>& nestedWhereFilters() const;
const std::vector<std::vector<DbVariant>>& nestedDbVariant() const;
```

---

## HavingFilter

HAVING clause builder (extends WhereFilter).

### Constructors

```cpp
HavingFilter();
using WhereFilter::WhereFilter;
```

The default constructor is implicit. Other constructors, including the string,
`DbVariant`, vector, and initializer-list forms, are inherited from `WhereFilter`.

**Example:**
```cpp
LazyOrm::HavingFilter hf = {{"[func]COUNT(*)", ">", 2}};
```

### Shared WHERE/HAVING condition contract

- `HavingFilter` inherits the condition tree and mutation operations from
  `WhereFilter`; its clause prefix is `HAVING` rather than `WHERE`.
- Use `WHERE` and `Having::HAVING` to access the trees. Other enum values
  select the same tree without inserting an operator. Put `{"OR"}` or
  `{"NOT"}` in the condition array to express logic. Homogeneous `std::string`
  or `DbVariant` token lists form one condition. For mixed runtime types use
  `WhereFilter(std::vector<DbVariant>{column, value})` to avoid competing
  conversions. Direct construction from a C string creates a raw fragment.
  Passing a null C-string pointer to this constructor throws `std::invalid_argument`.
- Filter assignment appends a nonempty operand rather than replacing existing
  state. Empty assignment is a no-op, as is self-assignment. `setNestedWhere()`
  and `setNestedHaving()` retain this append-like behavior; passing a snapshot
  structurally equal to the current filter is a no-op. Equality compares the
  tree representation, not semantic SQL equivalence.
- Use `setWhereFilterVector()` on either filter to replace its conditions, or
  pass an empty vector to clear them. Query-object copy assignment, unlike
  filter assignment, replaces the complete query state.
- Empty children and whitespace-only fragments do not emit conditions. Exact
  `AND`, `OR`, `NOT`, `AND NOT`, and `OR NOT` tokens are case-insensitive and
  whitespace-normalized. `AND`/`OR` followed by a separate `NOT`, including a
  two-element logical-token vector, is supported. Repeated unary `NOT`s are
  preserved. Consecutive binary tokens retain the last connective; leading
  binary and trailing operand-less tokens are ignored. A wholly logical-only
  restriction fails query generation instead of producing an unrestricted query.
- Raw SQL is opaque: a fragment beginning with `AND` or `OR` is not a logical
  token unless the entire fragment is an accepted operator. A raw tree operand
  is parenthesized when combined or negated; a standalone raw filter remains
  verbatim. Raw fragments and explicit `[no']`/``[no`]`` value expressions do not
  add parameters. SQL syntax inside raw fragments is the caller's responsibility.
- Ordinary identifiers are quoted with dialect quote doubling, even if they look
  like functions. Use the `[func]` identifier marker for expressions such as
  `[func]COUNT(*)`. PostgreSQL uses double quotes; MariaDB and SQLite use
  backticks, including in HAVING. Three-element conditions validate the operator
  against the supported comparison/predicate set (`=`, `!=`, `<>`, `<`, `<=`,
  `>`, `>=`, `<=>`, `IS [NOT]`, `[NOT] IN`, `[NOT] LIKE`, `[NOT] ILIKE`,
  `[NOT] SIMILAR TO`, `[NOT] REGEXP`, `[NOT] RLIKE`, `[NOT] GLOB`,
  `[NOT] MATCH`), five-element conditions require `[NOT] BETWEEN ... AND ...`,
  and invalid arities or invalid non-empty operands fail the entire filter.
- The existing case-insensitive string sentinels `"NULL"`, `"true"`, and
  `"false"` retain their SQL meanings. `"NULL text"`, `"NOT"`, and the empty
  string remain ordinary string values. Two-element NULL comparisons use
  `IS NULL`; explicit `IS`/`IS NOT` NULL comparisons need no bound value. An
  explicit `=` NULL comparison is not rewritten to `IS NULL` and binds a native
  NULL in parameterized SQL. `IN`/`NOT IN` expand non-empty `DbList` values in
  list order, including native NULLs, on all three dialects in both
  `queryString()` and `buildParameterized()`. Empty `DbList` behavior is
  dialect-specific on both paths: MariaDB and PostgreSQL reject empty `DbList`
  values, whereas SQLite permits generated `IN ()` and `NOT IN ()`. Nested
  `DbList` values and `DbList` outside `IN`/`NOT IN` are rejected.
- Parameters follow SQL traversal order: WHERE, HAVING, then LIMIT/OFFSET for
  SELECT. PostgreSQL uses sequential `$N` placeholders; MariaDB and SQLite use
  `?`. Regular SQL retains legacy scalar literal quoting; parameterized SQL
  retains native bound types rather than imitating that textual representation.
- HAVING is emitted by SELECT and SELECT DISTINCT between GROUP BY and ORDER BY.
  UPDATE, DELETE, and BULK UPDATE reject nonempty HAVING restrictions. Dedicated
  COUNT/CONTAINS and INSERT-family builders retain their existing behavior of
  ignoring HAVING. Aggregate/grouping validity is not checked by a SQL parser.
- Bulk UPDATE WHERE uses the same condition traversal and NULL/boolean sentinel
  rules. Its staging values retain their separate typed-data contract: a staging
  string `"NULL"` is still a string. Its existing identifier/operator whitelist
  and prohibition on raw WHERE expressions remain in effect.

---

## DbVariant

Variant type supporting multiple data types, declared in the `lazyvariant`
dependency's `DbVariant.h`.

### Constructors

```cpp
using Base = std::variant<std::monostate,std::string,UnsignedIntegerVariant,SignedIntegerVariant,SignedFloatingPointVariant,bool,BlobType,DbListType>;
using Base::variant;
```

Construction is inherited from `std::variant`; `DbVariant{}` default-constructs a
monostate. Strings (including string literals), unsigned and signed integer
types, floating-point types, booleans, `BlobType`, and `DbListType` are supported.
The numeric alternatives are themselves variants containing the corresponding
C++ numeric types.

**Example:**
```cpp
LazyOrm::DbVariant v1 = "Hello";
LazyOrm::DbVariant v2 = 42;
LazyOrm::DbVariant v3 = 3.14;
LazyOrm::DbVariant v4 = true;
```

---

### Methods

#### Conversion

```cpp
std::string typeName() const;
std::string toString() const;
unsigned long long toULongLong() const;
long long toLongLong() const;
long double toLongDouble() const;
bool toBool() const;
```

**Example:**
```cpp
LazyOrm::DbVariant v = "123";
std::string type = v.typeName();     // "string"
std::string str = v.toString();      // "123"
long long num = v.toLongLong();      // 123
```

---

#### Blobs and Lists

```cpp
bool isBlob() const;
BlobType toBlob() const;
bool isList() const;
DbListType toList() const;
```

`isBlob()` tests whether the stored alternative is `BlobType` (a
`std::vector<ByteType>`). `toBlob()` returns a copy for a blob, the bytes of a
string for a string, one byte (`0` or `1`) for a boolean, and the bytes of
`toString()` for other alternatives. Numeric conversion therefore produces text
bytes, not the native binary representation. `ByteType` is `std::byte` when
available, otherwise `uint8_t`.

`isList()` tests for the `DbListType` alternative. `toList()` returns a copy of
that list, or an empty list for any other alternative. An empty list alone does
not distinguish a stored empty list from a non-list value; check `isList()`.
`DbListType` supports `size()`, `empty()`, bounds-checked `at()`, and const
iteration. Element references and iterators refer to that list copy and must not
outlive it. `DbList` constructs the list alternative for IN conditions; the
parameterized builder expands an IN/NOT IN list into one placeholder per value.

**Example:**
```cpp
#include "DbList.h"

LazyOrm::DbVariant blob = LazyOrm::BlobType{LazyOrm::ByteType{0x41}};
bool binary = blob.isBlob();               // true
LazyOrm::BlobType bytes = blob.toBlob();   // copy

LazyOrm::DbVariant ids = LazyOrm::DbList{1, 2, 3};
bool listValue = ids.isList();              // true
auto values = ids.toList();                // keep the copy alive while iterating
auto first = values.at(0).toLongLong();     // 1
```

---

#### String Operations

```cpp
std::string toLowerString() const;
std::string toUpperString() const;
bool empty();
const size_t length() const;
bool contains(std::string substr) const;
bool startsWith(std::string prefix, bool caseSensitive=true) const;
std::string trim() const;
```

**Example:**
```cpp
LazyOrm::DbVariant v = "Hello World";
std::string lower = v.toLowerString();  // "hello world"
std::string upper = v.toUpperString();  // "HELLO WORLD"
bool hasHello = v.contains("Hello");    // true
```

---

#### SQL String Generation

```cpp
std::string setQuote() const;
std::string setBackTick() const;
std::string setDoubleQuote() const;
std::string toCleanString() const;
bool isUpdate() const;
```

**Example:**
```cpp
LazyOrm::DbVariant v = "John";
std::string quoted = v.setQuote();        // "'John'"
std::string backticked = v.setBackTick();  // "`John`"
```

---

#### Column Aliases

```cpp
static const std::string as(const std::string &columnName, const std::string &asName);
```

Returns `columnName + " as " + asName` by value for use as a projection key.
It does not quote, escape, or validate either argument itself; identifier
formatting is performed when the query builder renders the projection.

```cpp
LazyOrm::MariadbLazy query("users", LazyOrm::SELECT);
query << LazyOrm::DbVariant::as("name", "display_name");
```

---

#### Type Detection

```cpp
bool isMonostate();
bool isNumeric() const;
DbVariant alterStringToBestMatchType();
DbVariant alterStringToNumber();
```

`isMonostate()` checks the empty alternative and is non-const in the header.
`isNumeric()` tests whether a stored string parses completely as a number; it
returns false for alternatives that already store numeric values.

The numeric getters return zero when conversion fails; they do not modify the
stored value or expose a separate conversion status. Both string-mutation
helpers retain the original string if numeric parsing fails. `alterStringToNumber()`
requires a complete number (surrounding whitespace is accepted), while
`alterStringToBestMatchType()` also retains its precision-preservation check.

Integer getters reject nonfinite and out-of-range values and truncate valid
floating inputs toward zero. Negative values cannot wrap into unsigned results.
Numeric string getters check the parsed value against the original spelling,
so even some valid numeric spellings return zero. Allocation failures propagate.
Integer text retains all digits. Floating text retains the legacy six decimal
places before trimming fixed-point zeros, or six places in scientific notation.

`toBool()` uses positivity for numbers, nonemptiness for strings, blobs and
lists, and false for monostate. Scalar equality overloads use the corresponding
conversion, including zero on failed numeric conversion. String literals use
text comparison. For exact type checks use `typeName()` or inspect the variant.
`DbVariant{}` has an empty type name and empty `toString()`, while `"NULL"`
is a string. Both render as `NULL` with `setQuote()` under the legacy sentinel
rules. Blob bytes never select these sentinels or raw markers. Use bound
parameters to preserve binary data. `DbList{}` stores an empty list.

**Example:**
```cpp
LazyOrm::DbVariant v = "123";
bool numeric = v.isNumeric();  // true
LazyOrm::DbVariant num = v.alterStringToBestMatchType();  // Converts to number
```

---

#### Set

```cpp
DbVariant& set(DbVariant newVariant);
```

**Example:**
```cpp
LazyOrm::DbVariant v = "Hello";
v.set("World");  // Now v is "World"
```

---

## FilterVariant

Variant for filter conditions.

### Constructors

```cpp
FilterVariant();
using std::variant<DbVariant, std::vector<DbVariant>>::variant;
FilterVariant(std::vector<DbVariant> v);
```

Scalar construction (including from `DbVariant`) is inherited from
`std::variant`; the vector constructor is declared explicitly.

**Example:**
```cpp
LazyOrm::FilterVariant f1 = "name";
LazyOrm::FilterVariant f2 = {{"name", "age", "email"}};
```

---

### Methods

```cpp
bool empty() const;
void append(DbVariant &dbVariant);
std::vector<DbVariant> toDbVariants() const;
```

---

## DbList

List variant for IN clauses.

### Constructors

```cpp
DbList();
DbList(std::initializer_list<DbVariant> input);
```

**Example:**
```cpp
LazyOrm::DbList list = {1, 2, 3, 4, 5};
```

---

### Methods

```cpp
void setList(std::vector<DbVariant> list);
```

**Dialect and query-path contract:**

- In `WHERE` / `HAVING` `IN` and `NOT IN` conditions, non-empty `DbList` values
  expand in list order across all three dialects (into SQL literals in
  `queryString()` and per-element placeholders in `buildParameterized()`).
- Empty `DbList` behavior is dialect-specific in both `queryString()` and
  `buildParameterized()`: MariaDB and PostgreSQL reject empty `DbList` values,
  whereas SQLite permits generated `IN ()` and `NOT IN ()`.
- Nested `DbList` values, `DbList` in non-`IN`/`NOT IN` filter or write
  positions, and `DbList` parameters in `RAW_QUERY` (both `queryString()` and
  `buildParameterized()`) are rejected.

---

## JoinAbstract and JoinMariadb

Declared in `JoinAbstract.h` and `JoinMariadb.h`. `JoinAbstract` is an abstract
join builder; `JoinMariadb` is its concrete MariaDB implementation. Join builders
are separate from `AbstractLazy` and do not provide `buildParameterized()`.

### Join descriptors

```cpp
enum Primary { Primary };
enum Joins { Joins };
enum JoinRole : unsigned int { LeftJoin, RightJoin, InnerJoin, FullJoin, CrossJoin };

struct Joined
{
    JoinRole joinRole;
    LazyOrm joinedOne;
    std::string joinedColumn;
    std::string primaryColumn;

    Joined(const JoinRole &joinRole, const LazyOrm &joinedOneLazyOrm,
           const std::string &joinedColumn, const std::string &primaryColumn);
};
```

`Joined` copies the supplied query and column names. The column arguments are
the joined table's column first, then the primary table's column. A non-cross
join produces `primaryTable.primaryColumn = joinedTable.joinedColumn`; every
join uses the same primary query. `CrossJoin` ignores the column names.

### JoinAbstract methods

```cpp
JoinAbstract();
LazyOrm & operator[](const enum Primary &primary);
std::vector<Joined> & operator[](const enum Joins &joinType);
const LazyOrm & primaryOne() const;

virtual std::string propertiesToJoinedString(const LazyOrm &lazyOrm) const = 0;
virtual std::string joinedToString(const Joined &joined) const = 0;
virtual std::string queryString() const = 0;
std::string query_with_trim_consecutive_spaces() const;
```

Use `[LazyOrm::Primary]` to configure the stored primary query and
`[LazyOrm::Joins]` to replace or append join descriptors. These return mutable
references to state owned by the join builder. `primaryOne()` returns a const
reference to the same primary query. References must not outlive the builder;
normal `std::vector` invalidation rules apply to elements of the join list.

The public virtual rendering methods are also extension points for derived join
builders: `propertiesToJoinedString()` renders a query's projections,
`joinedToString()` renders one join clause, and `queryString()` renders the full
SELECT. `query_with_trim_consecutive_spaces()` returns `queryString()` unchanged,
preserving whitespace despite its name.

### JoinMariadb methods and limitations

```cpp
JoinMariadb();
std::string propertiesToJoinedString(const LazyOrm &lazyOrm) const override;
std::string joinedToString(const Joined &joined) const override;
std::string queryString() const override;
```

Projection keys are rendered in map order with MariaDB identifier quoting and
table qualification. The primary projections precede the joined projections;
join descriptors retain their vector order. `propertiesToJoinedString()` uses
the supplied query's table and property keys, not its property values or filters.
`joinedToString()` uses the descriptor and this join builder's primary table.
It returns one clause without a statement terminator. `queryString()` combines
the projections and clauses into a SELECT ending in `;`.

`LeftJoin`, `RightJoin`, `InnerJoin`, and `CrossJoin` are implemented. `FullJoin`
and invalid join roles return an empty clause and make the full query empty.
The full query also returns an empty string for missing/invalid table identifiers,
missing non-cross join columns, invalid projections, or no projections across
all tables. At least one projection must be supplied explicitly; `"*"` is
supported. Repeated table names are rejected; there is no table-alias API for
self joins. Filters stored in the primary or joined query are not transferred
to the join. There are no public WHERE/HAVING/ORDER BY/GROUP BY/LIMIT setters on
`JoinMariadb`; the base WHERE/HAVING state is protected, and its filtering object
is private.

**Example:**
```cpp
#include "JoinMariadb.h"

LazyOrm::MariadbLazy users("users", LazyOrm::SELECT);
users << "name";
LazyOrm::MariadbLazy orders("orders", LazyOrm::SELECT);
orders << "total";

LazyOrm::JoinMariadb joined;
joined[LazyOrm::Primary] = users;
joined[LazyOrm::Joins] = {
    {LazyOrm::LeftJoin, orders, "user_id", "id"}
};
std::string sql = joined.queryString();
// SELECT users.name and orders.total, with identifier quoting and
// LEFT JOIN `orders` ON `users`.`id` = `orders`.`user_id`.
```

---

## Transaction

Transaction classes generate SQL text for a sequence of statements. They do not
execute SQL, manage connections, detect execution failures, or issue `ROLLBACK`.
They do not by themselves guarantee atomic execution. The caller must execute the
generated SQL using the same appropriate database connection, detect failures,
and handle rollback according to the database and driver behavior. The generated
`COMMIT` text does not indicate that any database transaction has actually committed.

### Classes

```cpp
#include "TransactionMariadb.h"
#include "TransactionPostgre.h"
#include "TransactionSqlite.h"
#include "LazyTransaction.h"
```

`Transaction` is the common abstract base (declared in `Transaction.h`), not a
class template. `TransactionMariadb`, `TransactionPostgre`, `TransactionSqlite`,
and `LazyTransaction` derive from it. Construct a backend-specific class directly,
or use `LazyTransaction` and provide its `DBMS_TYPE` to the dispatch methods.

### Construction and statement storage

```cpp
Transaction();
Transaction(const std::initializer_list<LazyOrm> queries);
void append(const LazyOrm query);
std::vector<LazyOrm> queries() const;
```

Initializer-list construction and `append()` preserve insertion order. `queries()`
returns a copy of the stored statement collection. Backend transaction copy
constructors and assignment operators copy the contained statements.
The three backend classes each provide a default constructor, an initializer-list
constructor taking `LazyOrm` statements, a constructor taking `const Transaction&`,
and `void operator=(const Transaction&)`. Ordinary copies of the backend classes
and `LazyTransaction` also preserve statements and order. Appending to a copy or
modifying the vector returned by `queries()` does not modify the source.

### SQL generation

Each backend uses its corresponding `MariadbLazy`, `PostgreLazy`, or `SqliteLazy`
statement generator and transaction wrappers:

| Backend | Beginning | Ending |
| --- | --- | --- |
| MariaDB | `START TRANSACTION;` | `COMMIT;` |
| PostgreSQL | `BEGIN TRANSACTION;` | `COMMIT TRANSACTION;` |
| SQLite | `BEGIN TRANSACTION;` | `COMMIT;` |

```cpp
std::string queryString() const;
std::string queryStringWithoutBegining() const;
std::string query_with_trim_consecutive_spaces();
```

`queryString()` adds the backend's beginning and ending statements around the
contained SQL. An empty transaction therefore generates the beginning and ending
statements with no body. `queryStringWithoutBegining()` (the existing spelling)
returns only the contained statements, in order, with no transaction wrapper. It
does not modify the stored statements. For an empty transaction its output is the
empty string, while `queryString()` still includes the wrappers and no body. For
example, an empty SQLite transaction generates `BEGIN TRANSACTION; COMMIT;`.

Transaction generation appends one ASCII space after each contained query's SQL,
including the last query. `queryString()` also appends a space after the beginning
statement. It preserves the contained SQL exactly; it does not supply missing
statement terminators or a newline after a line comment. Supply complete,
backend-appropriate raw fragments (including the newline that ends a line comment
before subsequent SQL). If any constituent query fails generation and returns an
empty string, both transaction rendering methods return an empty string for the
whole transaction. No partial transaction SQL is returned, and the stored
statements remain unchanged. Arbitrary SQL syntax and execution outcomes remain
the caller's responsibility. Nested transactions and savepoints are not managed
by this API.

The historical transaction method `query_with_trim_consecutive_spaces()` is kept
for source compatibility and now returns exactly the same string as
`queryString()`. It does not collapse spaces: changing whitespace inside literals,
quoted identifiers, or comments can change SQL meaning. Use `queryString()` when
possible. This transaction behavior is separate from the regular query builders'
same-named method.

**Backend-specific example:**

```cpp
LazyOrm::MariadbLazy q1, q2, q3;
q1[LazyOrm::RAW_QUERY] = "SELECT 1;";
q2[LazyOrm::RAW_QUERY] = "SELECT 2;";
q3[LazyOrm::RAW_QUERY] = "SELECT 3;";
LazyOrm::TransactionMariadb transaction({q1, q2, q3});
std::string sql = transaction.queryString();
// SQL: START TRANSACTION; ... ; ... ; ... ; COMMIT;
```

### `LazyTransaction` dispatch

```cpp
enum DBMS_TYPE : unsigned int { Postgres = 0, MariaDB, Sqlite3 };
std::string queryString(const DBMS_TYPE &dbms) const;
std::string queryStringWithoutBegining(const DBMS_TYPE &dbms) const;
std::string query_with_trim_consecutive_spaces(const DBMS_TYPE &dbms) const;
```

Pass a supported DBMS value to select the dialect. An unsupported enum value
returns an empty string. The no-argument virtual generation overrides also return
an empty string because `LazyTransaction` has no default dialect to select.
The method with the historical trim name returns exactly `queryString(dbms)`.

```cpp
LazyOrm::LazyOrm statement;
statement[LazyOrm::RAW_QUERY] = "SELECT 'hello    world';";
LazyOrm::LazyTransaction transaction({statement});
std::string sql = transaction.queryString(LazyOrm::LazyTransaction::Postgres);
// BEGIN TRANSACTION; SELECT 'hello    world'; COMMIT TRANSACTION;
```

### Transaction example

```cpp
#include "TransactionMariadb.h"

LazyOrm::MariadbLazy q1, q2;
q1[LazyOrm::INSERT] = "users";
q1["name"] = "John";
q2[LazyOrm::INSERT] = "audit_log";
q2["action"] = "created user";

LazyOrm::TransactionMariadb transaction;
transaction.append(q1);
transaction.append(q2);

std::string sql = transaction.queryString();
std::string statementsOnly = transaction.queryStringWithoutBegining();
// sql: START TRANSACTION; INSERT ... ; INSERT ... ; COMMIT;
// statementsOnly: INSERT ... ; INSERT ... ;
```

---

## Result

Result container for query results, declared in the `lazyvariant` dependency's
`Result.h`. It derives from `std::vector<ResultRow>` and stores rows and metadata
supplied by the caller or database adapter; the query builders do not populate it.
`Result.h` includes the complete `ResultRow` definition.

### Methods

#### Error Handling

```cpp
bool hasError() const;
void setError(std::string errorMessage);
std::string errorMessage() const;
```

`hasError()` checks only whether the stored error message is nonempty.
`setError()` replaces that message; it does not change the query state.

**Example:**
```cpp
LazyOrm::Result result;
if (result.hasError()) {
    std::cout << result.errorMessage() << std::endl;
}
```

---

#### Query State

```cpp
QueryState queryState() const;
void setQueryState(QueryState newQueryState);
```

These read and replace caller-managed state. The `QueryState` enum in `Result.h`
contains `UndefinedQuery`, `QuerySuccess`, `QueryFailed`, `QueryExecuting`, and
`NoResultQuery`, in that order starting at zero. State changes do not execute SQL
or change the error message, rows, or other metadata. `setError()` likewise does
not change the query state.

New results start with `UndefinedQuery`, zero affected rows, zero insert ID,
and an empty error message, including through inherited vector constructors.
Assigning a default-constructed `Result` replaces rows and metadata with these
defaults. `clear()` remains a vector operation that clears rows only. Copy
assignment commits rows and metadata together after copying succeeds. Moving a
result transfers its state and resets the source to the default state; self-move
assignment preserves the object.

The initial result schema is empty. Copy construction and assignment copy
rows, state, message, affected count and insert ID, sharing the schema.
`swap(Result&)` exchanges all these fields. A move may allocate a default
schema for the source before transferring state. If that fails both results
remain unchanged. `setQueryState()` stores the supplied enum without validation.

```cpp
LazyOrm::Result result;
result.setQueryState(LazyOrm::QueryExecuting);
result.setQueryState(LazyOrm::QuerySuccess);
bool succeeded = result.queryState() == LazyOrm::QuerySuccess;
```

---

#### Metadata

```cpp
size_t affectedRows() const;
void setAffectedRows(size_t affectedRows);
unsigned long long insertId() const;
void setInsertId(unsigned long long insertId);
std::vector<std::string> columnNames() const;
std::string columnName(size_t index) const;
size_t columnsSize() const;
void setColumnNames(const std::vector<std::string> &columnNames);
void setColumnNames(std::shared_ptr<std::vector<std::string>> columnNamesPtr);
```

`columnNames()` returns a copy, and `columnName()` returns an empty string for an
out-of-range index. The vector setter copies the names; the `shared_ptr` overload
stores shared ownership of the supplied vector. A null pointer throws
`std::invalid_argument` without changing the result. Replacing the schema also
attaches it to existing rows, so iteration, serialization, and row access see
the same column names. Results without a schema preserve the metadata of
self-describing inserted rows. Column-name vectors can intentionally be shared
between results, rows, and callers; externally mutating one changes that shared
schema. Row values themselves are copied independently.

An explicitly supplied empty vector is also shared. `resize()` attaches the
schema to new rows. Assigning or swapping a row directly through a reference
replaces that row's own schema. Const access and serialization preserve it.
Call `setColumnNames()` to reattach a common schema. Mutations through a base
`std::vector` reference bypass result-specific operations. Row references
follow vector invalidation rules. `Result::operator[]` requires a valid index.

**Example:**
```cpp
result.setAffectedRows(1);
result.setInsertId(42);
std::cout << "Affected rows: " << result.affectedRows() << std::endl;
std::cout << "Insert ID: " << result.insertId() << std::endl;
```

---

#### String Representation

```cpp
std::string toString() const;
std::string toIndentedString() const;
```

These diagnostic strings follow unordered cell iteration order. Monostate
renders as `null` and the string `"NULL"` retains its quotes. The format does
not provide general JSON escaping. A cell outside the schema throws
`std::out_of_range` during serialization. Supply names for all numeric keys.

**Example:**
```cpp
std::cout << result.toString() << std::endl;
std::cout << result.toIndentedString() << std::endl;
```

---

#### Access

```cpp
ResultRow value(unsigned long long index);
```

Returns a row by value, or an empty row for an out-of-range index. The method is
non-const, unlike the metadata getters above. Changing the returned row's values
does not change the stored row; column-name metadata uses shared ownership.

**Example:**
```cpp
if (result.size() > 0) {
    LazyOrm::ResultRow row = result.value(0);
}
```

---

## ResultRow

Single row result container.

### Methods

#### Access

```cpp
DbVariant value(const std::string key, const DbVariant dbVariant={}) const;
DbVariant operator[](const std::string key) const;
DbVariant at(unsigned long long columnIndex) const;
DbVariant value(unsigned long long columnIndex) const;
```

Numeric access uses the stored column index, independently of unordered-map
iteration order. Missing indices return a monostate; named `value()` returns its
supplied fallback if either the name or its cell is missing. These row accessors
retain their existing non-throwing missing-value convention, unlike `Result::at()`,
which uses vector bounds checking and throws `std::out_of_range`.

**Examples:**

```cpp
LazyOrm::ResultRow row;

// By column name
LazyOrm::DbVariant name = row.value("name", "unknown");
LazyOrm::DbVariant email = row["email"];

// By column index
LazyOrm::DbVariant firstCol = row.at(0);
LazyOrm::DbVariant secondCol = row.value(1);
```

---

#### Insert

```cpp
void insert(const std::string key, DbVariant dbVariant);
```

Inserting an existing column name replaces its cell. Duplicate names resolve
to the first index. A new name that would overwrite an unnamed numeric cell
throws `std::invalid_argument`. Row copy assignment stages both cells and
schema. Row moves and `swap(ResultRow&)` are nonthrowing. A moved-from row
still shares its schema. Adding a name can invalidate references into the
shared name vector and exposes the new name to all sharing rows. Other rows
receive no new cells. A failed new-column
allocation leaves the cell and shared name list unchanged. `setColumnNamesPtr()`
rejects null with `std::invalid_argument` before modifying metadata. Rows keep
shared ownership of their schema after their result is destroyed, and moved-from
rows retain usable metadata for subsequent insertions.

**Example:**
```cpp
LazyOrm::ResultRow row;
row.insert("name", "John");
row.insert("age", 30);
```

---

#### String Representation

```cpp
std::string toString() const;
std::string toIndentedString() const;
```

---

## Enum Types

### Query

```cpp
enum Query : int {
    UNDEFINED = -1,
    INIT = 0,
    INSERT = 10,
    SELECT,
    UPDATE,
    DELETE,
    INSERT_UPDATE,
    BULK_INSERT,
    INSERT_IGNORE,
    BULK_UPDATE,
    SELECT_DISTINCT,
    CONTAINS,
    COUNT,
    RAW_QUERY
};
```

### Filters

```cpp
enum Filters : int {
    None = -10,
    ORDERBY = 1,
    ORDERBY_DESC,
    ORDERBY_ASC,
    LIMIT,
    GROUPBY
};
```

### NestedWhere

```cpp
enum NestedWhere {
    NNone = -10,
    WHERE = 0,
    AND = 1,
    OR,
    NOT
};
```

### Having

```cpp
enum class Having {
    NNone = -10,
    HAVING = 0,
    AND = 1,
    OR,
    NOT
};
```

### Count

```cpp
enum Count {
    COUNT_PROPS = 0
};
```

### Primary_Key

```cpp
enum Primary_Key {
    PrimaryKey = 0
};
```

### Unique_Keys

```cpp
enum Unique_Keys {
    UniqueKeys = 0
};
```

---

## Complete Examples

### Full CRUD Example

```cpp
#include "MariadbLazy.h"
#include "TransactionMariadb.h"
#include <iostream>

void CRUDExample() {
    // INSERT
    LazyOrm::MariadbLazy insert;
    insert[LazyOrm::INSERT] = "users";
    insert["name"] = "John Doe";
    insert["email"] = "john@example.com";
    insert["age"] = 30;
    std::cout << insert.query_with_trim_consecutive_spaces() << std::endl;

    // SELECT
    LazyOrm::MariadbLazy select;
    select[LazyOrm::SELECT] = "users";
    select << "name" << "email" << "age";
    select[LazyOrm::WHERE] = {{"age", ">=", "18"}};
    select[LazyOrm::ORDERBY_DESC] = {{"created_at"}};
    select[LazyOrm::LIMIT] = "0,10";
    std::cout << select.query_with_trim_consecutive_spaces() << std::endl;

    // UPDATE
    LazyOrm::MariadbLazy update;
    update[LazyOrm::UPDATE] = "users";
    update["email"] = "newemail@example.com";
    update[LazyOrm::WHERE] = {{"id", "=", "1"}};
    std::cout << update.query_with_trim_consecutive_spaces() << std::endl;

    // DELETE
    LazyOrm::MariadbLazy del;
    del[LazyOrm::DELETE] = "users";
    del[LazyOrm::WHERE] = {{"id", "=", "1"}};
    std::cout << del.query_with_trim_consecutive_spaces() << std::endl;
}
```

### Bulk Operations Example

```cpp
void BulkOperationsExample() {
    // Bulk INSERT
    LazyOrm::MariadbLazy bulkInsert;
    bulkInsert[LazyOrm::BULK_INSERT] = "users";
    bulkInsert.setProperties({
        {{"name", "John"}, {"email", "john@example.com"}, {"age", 30}},
        {{"name", "Jane"}, {"email", "jane@example.com"}, {"age", 25}},
        {{"name", "Bob"}, {"email", "bob@example.com"}, {"age", 35}}
    });
    std::cout << bulkInsert.query_with_trim_consecutive_spaces() << std::endl;
}
```

### Complex WHERE Example

```cpp
void ComplexWhereExample() {
    LazyOrm::MariadbLazy select;
    select[LazyOrm::SELECT] = "users";
    select << "name" << "email" << "age";

    LazyOrm::WhereFilter where = {
        {
            {"name", "like", "John%"},
            {"OR"},
            {"name", "like", "Jane%"}
        },
        {"AND"},
         {"age", "between", "18", "AND", "65"},
        {"AND"},
        {"active", true}
    };

    select[LazyOrm::WHERE] = where;
    std::cout << select.query_with_trim_consecutive_spaces() << std::endl;
}
```

### Transaction Example

```cpp
void TransactionExample() {
    LazyOrm::MariadbLazy q1, q2, q3;
    q1[LazyOrm::INSERT] = "users";
    q1["name"] = "John";

    q2[LazyOrm::INSERT] = "users";
    q2["name"] = "Jane";

    q3[LazyOrm::INSERT] = "users";
    q3["name"] = "Bob";

    LazyOrm::TransactionMariadb transaction({q1, q2, q3});
    std::cout << transaction.queryString() << std::endl;
}
```

### Aggregation Example

```cpp
void AggregationExample() {
    LazyOrm::MariadbLazy select;
    select[LazyOrm::SELECT] = "users";
    select << "department";
    select[LazyOrm::COUNT_PROPS] = {"*"};
    select[LazyOrm::GROUPBY] = {{"department"}};

    LazyOrm::HavingFilter having = {{"[func]COUNT(*)", ">", 2}};
    select[LazyOrm::Having::HAVING] = having;

    std::cout << select.query_with_trim_consecutive_spaces() << std::endl;
}
```
