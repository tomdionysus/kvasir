//
// Kvasir - The Distributed Relational Database
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

#pragma once

#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "kvasir/catalog/catalog.h"
#include "kvasir/exec/expression.h"
#include "kvasir/exec/process_list.h"
#include "kvasir/txn/store.h"

// information_schema, read only, as MySQL 8.4.13 shows it (observed): the
// SCHEMATA, TABLES and COLUMNS views, built from the catalog, and PROCESSLIST,
// from the node's connections, when a statement names them. Each column has the type MySQL holds it in (names
// utf8mb3_bin, other text utf8mb3_general_ci, so a client is told them in
// its results' collation with their BINARY flags kept), and each value is
// the text MySQL shows. MySQL's other views are refused as not yet supported;
// TABLES' CREATE_TIME, UPDATE_TIME and CHECK_TIME are refused when named,
// until Kvasir has temporal types; its storage figures (TABLE_ROWS, the byte
// sizes, AUTO_INCREMENT, which MySQL takes from InnoDB's cached statistics)
// are NULL.
namespace kvasir::exec {

inline constexpr std::string_view information_schema_name = "information_schema";

// Whether a database name is information_schema's, in any case (observed).
bool is_information_schema(std::string_view database);

// The column's type as MySQL writes it (observed): a display width only for
// TINYINT(1) and a ZEROFILL column, which is unsigned.
std::string column_type(const catalog::ColumnType& t);

struct View {
  // Its name and columns: each column's ColumnType reads its text as a
  // value.
  catalog::Table table;
  // Each column's type as MySQL holds it, read directly, and read through
  // a temporary table (a statement with ORDER BY, GROUP BY or DISTINCT),
  // where some differ (observed).
  std::vector<ResultType> types;
  std::vector<ResultType> ordered;
  // Columns refused when a statement names them: the reason, or empty.
  std::vector<std::string> refused;
  std::vector<txn::Row> rows;
  // A derived table's rows, not one of information_schema's views.
  bool derived = false;
  // A derived table's columns as strings beside others see them, each as
  // coercible as what it selects; empty for information_schema's views,
  // whose columns are a table's.
  std::vector<TextOperand> texts;
  // A derived table MySQL knows to hold at most one row: it groups no rows
  // through a temporary table.
  bool one_row = false;
  // A derived table's columns that are the same in every row, which GROUP BY
  // need not name under ONLY_FULL_GROUP_BY.
  std::vector<size_t> constants;
  // MySQL reads a derived table as part of the query around it, and knows its
  // constants whatever that groups by; one it holds as a table gives them only
  // beside a column of its own that is grouped (observed).
  bool merged = false;
};

// Whether a view's name is PROCESSLIST, which MySQL warns is deprecated.
bool is_process_list(std::string_view view);

// The connections `user` is shown, its own, by id: their text in utf8mb3, a
// question mark for whatever that does not hold (observed).
std::vector<Process> shown_processes(const ProcessList& processes, const std::string& user);

// The view `name` names (in any case), built from `catalog` now, or from
// `processes` for `user`. Throws
// SqlError: 1109 for a name MySQL does not have, 1235 for one of MySQL's
// views Kvasir does not build yet.
View information_schema_view(const std::string& name, const catalog::Catalog& catalog, const ProcessList& processes, const std::string& user);

}  // namespace kvasir::exec
