# Changelog

All notable user-visible changes to LazyOrm-CPP since `v1.1.0` (`0bc9bb76c8951a2a0c659e9d7b03cd654aed7ef9`) are documented in this file.

## [1.2.0] - Unreleased

### Added

- Installed `RawQueryHelper.h` (`LazyOrm::RawQuery`) providing dialect-aware raw SQL placeholder scanning and parameter resolution.
- Added `AbstractLazy::setTableName(const std::string&)` and `AbstractLazy::tableName() const` as the correctly spelled table-name API.
- Constrained `AbstractLazy::setProperties` and `WhereFilter` overloads to disambiguate key/value pairs, flat C-string key lists, and C-string tokens vs. raw condition strings.
- Added `LAZYORM_COVERAGE` CMake option (`OFF` by default; GCC/Clang `--coverage` instrumentation).

### Changed

- **Public API and query construction:**
  - JSON-like object/array query construction remains the primary user-facing style, with function-based APIs continuing to be supported.
  - Added `const` qualification to `AbstractLazy::query_with_trim_consecutive_spaces()` and `LazyTransaction::query_with_trim_consecutive_spaces(const DBMS_TYPE&)`; these compatibility aliases preserve all SQL whitespace.
  - Made `LazyOrm::queryString()` no-arg override `protected`; callers select a dialect via `queryString(const DBMS_TYPE&)` or `buildParameterized(const DBMS_TYPE&)`.
  - Fixed `RAW_QUERY` `COUNT(...)` handling so `COUNT(...)` supplied under `RAW_QUERY` remains a raw parameter instead of populating `SELECT` counts.
  - Fixed singleton comma-string `LIMIT` handling and `setFilter({"ORDERBY_DESC", "id"})` / `setFilter({"ORDERBY_ASC", "id"})` named direction dispatch.
  - Pinned `lazy-variant` dependency to `4a9fca85aca9eb01adadf8e6ef0d33d189024854`.
- **Dialect-specific compatibility:**
  - **Empty `DbList`:** MariaDB and PostgreSQL reject empty `DbList` values in both `queryString()` and `buildParameterized()`; SQLite permits generated `IN ()` and `NOT IN ()` on both paths.
  - **SQLite `INSERT_IGNORE` quoting:** Regular `queryString()` retains double-quoted identifiers (`"..."`), whereas `buildParameterized()` uses backticks (`` `...` ``).
  - **MariaDB `RawQuery` scanner:** Caller-supplied `RAW_QUERY` scanning assumes default MariaDB SQL mode with `ANSI_QUOTES` disabled.

### Security and Validation

- **Dialect-aware literal escaping:** Regular `queryString()` routes `string` and `BlobType` values through `''` quote doubling without backslash escapes or embedded `\0` bytes across all three dialects.
- **MariaDB regular SQL restrictions:** Regular `queryString()` on MariaDB rejects `string` values, `BlobType` values, and projection aliases containing `\` or embedded `\0` bytes so generated literals remain independent of `NO_BACKSLASH_ESCAPES`. Use `buildParameterized()` to bind `string` and `BlobType` payloads containing `\` or `\0` untouched.
- **Structural and identifier validation:** Validated table names (`table` / `schema.table`), PostgreSQL `PrimaryKey` (`RETURNING`), `UniqueKeys`, `WHERE`/`HAVING` operators and `BETWEEN ... AND ...` connectives/arities, `LIMIT`/`OFFSET` operands, and `ORDER BY`/`GROUP BY` items; escaped embedded quote characters inside identifiers and aliases; removed `[no']`/`[no`]`/`*` table bypasses in `JoinMariadb`.
- **Bulk UPDATE validation:** Rejected nonempty `LIMIT`, `ORDER BY`, `GROUP BY`, `HAVING`, raw `WHERE` fragments, invalid column identifiers, and duplicate or mixed-category primary keys.
- **`DbList` restrictions:** Rejected `DbList` outside `IN`/`NOT IN` and in `RAW_QUERY` (both `queryString()` and `buildParameterized()`).
- **Fail-closed behavior:** Invalid query construction or SQL generation returns empty SQL (`""` from `queryString()`, or `{}` with empty `sql` and `params` from `buildParameterized()`).

### Compatibility and Migration

- **Recompile required:** Class layouts, virtual destructors/vtables, and enum underlying types changed since `v1.1.0`. ABI stability is not guaranteed; consumers must recompile against the updated headers and library.
- **Table-name API aliases:** The legacy misspelled methods `AbstractLazy::setTabeName()` and `AbstractLazy::tabeName()` remain available (un-deprecated) as compatibility aliases forwarding to `setTableName()` and `tableName()`.
- **MariaDB literals:** Replace regular `queryString()` calls carrying `\` or `\0` in `string`/`BlobType` values with `buildParameterized()`.
- **Fail-closed checks:** Always check `!sql.empty()` (or `parameterized.sql.empty()`) before executing generated SQL.
- **Trusted raw SQL boundaries:** `RAW_QUERY` SQL text, 1-element `WhereFilter`/`HavingFilter` fragments, `[func]`, `[no']`/`[no`]`, and arithmetic/string `LIMIT` expressions are not bound and remain the caller's responsibility.
- **Execution and transactions:** Query builders and transaction classes generate SQL text only; callers are responsible for database execution, connection management, and rollback handling.
- **Testing scope:** Automated tests verify SQL generation and CMake package consumption without executing queries against live database servers.

### Build and Packaging

- Exported `lazyorm::lazyorm` CMake target propagating C++20, public include directories, and `lazyvariant::lazyvariant`.
- Added relocatable `GNUInstallDirs` installation with `SameMajorVersion` package compatibility, external `lazyvariant` discovery, and bundled `lazy-variant` fallback.
- Aligned `CMakeLists.txt` and `conanfile.py` package version to `1.2.0`.

### Testing

- Expanded the SQL-generation, validation, composition, and CMake static/shared package-consumer regression suite (362 CTest cases; no live database execution tests).
