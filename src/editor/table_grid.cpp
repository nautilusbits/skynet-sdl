#include "editor/table_grid.h"

#include <cctype>
#include <cerrno>
#include <cmath>
#include <cstdlib>
#include <limits>
#include <memory>
#include <stdexcept>
#include <utility>

#include "data/table_schemas.h"
#include "editor/table_sources.h"

namespace skynet::editor {
namespace {

bool is_space(char c) { return std::isspace(static_cast<unsigned char>(c)) != 0; }

std::string trim(std::string_view text) {
    std::size_t start = 0;
    std::size_t end = text.size();
    while (start < end && is_space(text[start])) {
        ++start;
    }
    while (end > start && is_space(text[end - 1])) {
        --end;
    }
    return std::string(text.substr(start, end - start));
}

bool equals_ignore_case(std::string_view a, std::string_view b) {
    if (a.size() != b.size()) {
        return false;
    }
    for (std::size_t i = 0; i < a.size(); ++i) {
        if (std::tolower(static_cast<unsigned char>(a[i])) !=
            std::tolower(static_cast<unsigned char>(b[i]))) {
            return false;
        }
    }
    return true;
}

// The C# long.TryParse with NumberStyles.Integer: surrounding white space and
// one leading sign, then decimal digits.
bool parse_long_integer(std::string_view text, long long& value) {
    const std::string input = trim(text);
    if (input.empty()) {
        return false;
    }
    std::size_t at = 0;
    if (input[at] == '+' || input[at] == '-') {
        ++at;
    }
    if (at == input.size()) {
        return false;
    }
    for (std::size_t i = at; i < input.size(); ++i) {
        if (std::isdigit(static_cast<unsigned char>(input[i])) == 0) {
            return false;
        }
    }

    errno = 0;
    char* end = nullptr;
    const long long parsed = std::strtoll(input.c_str(), &end, 10);
    if (end != input.c_str() + input.size() || errno == ERANGE) {
        return false;
    }
    value = parsed;
    return true;
}

// The C# double.TryParse with NumberStyles.Float: surrounding white space, a
// leading sign, digits with an optional point and exponent (no thousands, no
// hex), and the invariant culture's NaN and infinity spellings.
bool parse_double_invariant(std::string_view text, double& value) {
    const std::string input = trim(text);
    if (input.empty()) {
        return false;
    }
    if (equals_ignore_case(input, "Infinity") ||
        equals_ignore_case(input, "+Infinity")) {
        value = std::numeric_limits<double>::infinity();
        return true;
    }
    if (equals_ignore_case(input, "-Infinity")) {
        value = -std::numeric_limits<double>::infinity();
        return true;
    }
    if (equals_ignore_case(input, "NaN")) {
        value = std::numeric_limits<double>::quiet_NaN();
        return true;
    }

    std::size_t at = 0;
    if (input[at] == '+' || input[at] == '-') {
        ++at;
    }
    std::size_t digits = 0;
    while (at < input.size() &&
           std::isdigit(static_cast<unsigned char>(input[at])) != 0) {
        ++at;
        ++digits;
    }
    if (at < input.size() && input[at] == '.') {
        ++at;
        while (at < input.size() &&
               std::isdigit(static_cast<unsigned char>(input[at])) != 0) {
            ++at;
            ++digits;
        }
    }
    if (digits == 0) {
        return false;
    }
    if (at < input.size() && (input[at] == 'e' || input[at] == 'E')) {
        ++at;
        if (at < input.size() && (input[at] == '+' || input[at] == '-')) {
            ++at;
        }
        std::size_t exponent_digits = 0;
        while (at < input.size() &&
               std::isdigit(static_cast<unsigned char>(input[at])) != 0) {
            ++at;
            ++exponent_digits;
        }
        if (exponent_digits == 0) {
            return false;
        }
    }
    if (at != input.size()) {
        return false;
    }

    errno = 0;
    char* end = nullptr;
    const double parsed = std::strtod(input.c_str(), &end);
    if (end != input.c_str() + input.size()) {
        return false;
    }
    value = parsed;
    return true;
}

}  // namespace

// One cell's edit; the next edit of the same cell merges into it (a typed
// number, a drag).
class TableGrid::CellEdit final : public retroeng::editor::UndoCommand {
public:
    CellEdit(TableGrid& grid, std::string key, int column, CellValue before,
             CellValue after)
        : grid_(grid),
          key_(std::move(key)),
          column_(column),
          before_(std::move(before)),
          after_(std::move(after)) {}

    std::string label() const override {
        return grid_.source().name() + " " + key_ + " " +
               grid_.columns().at(static_cast<std::size_t>(column_)).key;
    }

    void do_it() override { grid_.put_cell(key_, column_, after_); }

    void undo() override { grid_.put_cell(key_, column_, before_); }

    bool try_merge(const retroeng::editor::UndoCommand& next) override {
        const CellEdit* edit = dynamic_cast<const CellEdit*>(&next);
        if (edit == nullptr || &edit->grid_ != &grid_ ||
            edit->key_ != key_ || edit->column_ != column_) {
            return false;
        }
        after_ = edit->after_;
        return true;
    }

private:
    TableGrid& grid_;
    std::string key_;
    int column_ = 0;
    CellValue before_;
    CellValue after_;
};

// A whole row replaced, added (before null) or removed (after null).
class TableGrid::RowEdit final : public retroeng::editor::UndoCommand {
public:
    RowEdit(TableGrid& grid, std::string key, const Row* before,
            const Row* after, std::string verb)
        : grid_(grid),
          key_(std::move(key)),
          before_(before != nullptr ? std::optional<Row>(*before)
                                    : std::nullopt),
          after_(after != nullptr ? std::optional<Row>(*after) : std::nullopt),
          verb_(std::move(verb)) {}

    std::string label() const override {
        return verb_ + " " + grid_.source().name() + " " + key_;
    }

    void do_it() override { grid_.put_row(key_, after_); }

    void undo() override { grid_.put_row(key_, before_); }

    bool try_merge(const retroeng::editor::UndoCommand&) override {
        return false;
    }

private:
    TableGrid& grid_;
    std::string key_;
    std::optional<Row> before_;
    std::optional<Row> after_;
    std::string verb_;
};

GridColumn::GridColumn(std::string column_key, CellKind column_kind,
                       std::vector<GridChoice> column_choices,
                       bool is_read_only)
    : key(std::move(column_key)),
      kind(column_kind),
      choices(std::move(column_choices)),
      read_only(is_read_only) {}

std::string GridColumn::label(const CellValue& value) const {
    for (const GridChoice& choice : choices) {
        if (TableGrid::same(choice.value, value)) {
            return choice.label;
        }
    }
    return TableGrid::text(value);
}

TableGrid::TableGrid(const TableSource& source,
                     retroeng::VirtualFileSystem* under,
                     std::optional<std::string> folder)
    : source_(&source), folder_(std::move(folder)) {
    const LoadedTable loaded = source_->load(under, folder_);
    for (const Row& base_row : loaded.base) {
        const std::string key = key_of(base_row);
        if (!base_.emplace(key, base_row).second) {
            throw std::runtime_error("Table " + source_->name() +
                                     ": duplicate row key " + key);
        }
    }
    rows_ = loaded.rows;
    saved_ = copy_rows(rows_);
}

const std::vector<GridColumn>& TableGrid::columns() const {
    return source_->columns();
}

bool TableGrid::dirty() const {
    if (rows_.size() != saved_.size()) {
        return true;
    }
    for (std::size_t i = 0; i < rows_.size(); ++i) {
        if (!same_row(rows_[i], saved_[i])) {
            return true;
        }
    }
    return false;
}

int TableGrid::changed_rows() const {
    int count = 0;
    for (const Row& current : rows_) {
        if (row_changed(current)) {
            ++count;
        }
    }
    return count;
}

std::string TableGrid::key_of(const Row& row) { return text(row.at(0)); }

const Row* TableGrid::row(const std::string& key) const {
    for (const Row& candidate : rows_) {
        if (key_of(candidate) == key) {
            return &candidate;
        }
    }
    return nullptr;
}

Row* TableGrid::find_row(const std::string& key) {
    for (Row& candidate : rows_) {
        if (key_of(candidate) == key) {
            return &candidate;
        }
    }
    return nullptr;
}

const Row* TableGrid::base_of(const Row& row) const {
    const auto found = base_.find(key_of(row));
    return found != base_.end() ? &found->second : nullptr;
}

bool TableGrid::cell_changed(const Row& row, int column) const {
    const Row* base = base_of(row);
    const std::size_t at = static_cast<std::size_t>(column);
    return base == nullptr || !same(base->at(at), row.at(at));
}

bool TableGrid::row_changed(const Row& row) const {
    const Row* base = base_of(row);
    return base == nullptr || !same_row(*base, row);
}

std::string TableGrid::set(retroeng::editor::UndoStack& history,
                           const std::string& key, int column,
                           CellValue value) {
    const Row* current = row(key);
    if (current == nullptr) {
        return source_->name() + ": no row " + key;
    }

    const GridColumn& info = columns().at(static_cast<std::size_t>(column));
    if (info.read_only || column == 0) {
        return source_->name() + ": " + info.key + " is not edited";
    }

    const std::size_t at = static_cast<std::size_t>(column);
    if (same(current->at(at), value)) {
        return source_->name() + " " + key + " " + info.key + " is " +
               text(value) + " already";
    }

    history.execute(std::make_unique<CellEdit>(*this, key, column,
                                               current->at(at), value));
    return source_->name() + " " + key + " " + info.key + " = " + text(value);
}

std::string TableGrid::revert_cell(retroeng::editor::UndoStack& history,
                                   const std::string& key, int column) {
    const Row* current = row(key);
    const Row* base = current != nullptr ? base_of(*current) : nullptr;
    if (current != nullptr && base != nullptr) {
        return set(history, key, column,
                   base->at(static_cast<std::size_t>(column)));
    }
    return source_->name() + ": " + key + " has no base";
}

std::string TableGrid::revert_row(retroeng::editor::UndoStack& history,
                                  const std::string& key) {
    const Row* current = row(key);
    if (current == nullptr) {
        return source_->name() + ": no row " + key;
    }
    if (!row_changed(*current)) {
        return source_->name() + " " + key + " is the base already";
    }

    history.execute(std::make_unique<RowEdit>(*this, key, current,
                                              base_of(*current), "Revert"));
    return source_->name() + " " + key + " reverted";
}

std::optional<std::string> TableGrid::add_row(
    retroeng::editor::UndoStack& history, const std::string& from_key) {
    if (!source_->can_add()) {
        return std::nullopt;
    }
    const Row* from = row(from_key);
    if (from == nullptr) {
        return std::nullopt;
    }
    const std::optional<Row> added = source_->new_row(*from, rows_);
    if (!added) {
        return std::nullopt;
    }

    const std::string key = key_of(*added);
    history.execute(std::make_unique<RowEdit>(*this, key, nullptr, &*added,
                                              "Add"));
    return key;
}

std::string TableGrid::put(retroeng::editor::UndoStack& history,
                           Row replacement) {
    const std::string key = key_of(replacement);
    const Row* old = row(key);
    if (old != nullptr && same_row(*old, replacement)) {
        return source_->name() + " " + key + " is so already";
    }

    history.execute(std::make_unique<RowEdit>(
        *this, key, old, &replacement, old != nullptr ? "Set" : "Add"));
    return source_->name() + " " + key + " " +
           (old != nullptr ? "set" : "added");
}

std::vector<std::string> TableGrid::save() {
    if (!folder_) {
        throw std::runtime_error("No mod to save to");
    }

    std::vector<Row> base_rows;
    base_rows.reserve(base_.size());
    for (const auto& entry : base_) {
        base_rows.push_back(entry.second);
    }

    std::vector<std::string> written =
        source_->save(*folder_, base_rows, rows_);
    saved_ = copy_rows(rows_);
    if (changed) {
        changed();
    }
    return written;
}

bool TableGrid::same(const CellValue& a, const CellValue& b) {
    const bool a_null = std::holds_alternative<std::monostate>(a);
    const bool b_null = std::holds_alternative<std::monostate>(b);
    if (a_null || b_null) {
        return a_null && b_null;
    }

    const long long* a_whole = std::get_if<long long>(&a);
    const long long* b_whole = std::get_if<long long>(&b);
    const double* a_real = std::get_if<double>(&a);
    const double* b_real = std::get_if<double>(&b);
    if (a_whole != nullptr && b_whole != nullptr) {
        return *a_whole == *b_whole;
    }
    // C# a.Equals(b): two NaNs are the same cell, unlike ==.
    if (a_real != nullptr && b_real != nullptr) {
        return *a_real == *b_real ||
               (std::isnan(*a_real) && std::isnan(*b_real));
    }
    if (a_whole != nullptr && b_real != nullptr) {
        return static_cast<double>(*a_whole) == *b_real;
    }
    if (a_real != nullptr && b_whole != nullptr) {
        return *a_real == static_cast<double>(*b_whole);
    }

    const std::string* a_text = std::get_if<std::string>(&a);
    const std::string* b_text = std::get_if<std::string>(&b);
    return a_text != nullptr && b_text != nullptr && *a_text == *b_text;
}

std::string TableGrid::text(const CellValue& value) {
    if (std::holds_alternative<std::monostate>(value)) {
        return "-";
    }
    if (const long long* whole = std::get_if<long long>(&value)) {
        return std::to_string(*whole);
    }
    if (const double* real = std::get_if<double>(&value)) {
        return data::table_schemas::format_number(*real);
    }
    return std::get<std::string>(value);
}

bool TableGrid::try_parse(const GridColumn& column, std::string_view input,
                          CellValue& value) {
    value = CellValue{};

    for (const GridChoice& choice : column.choices) {
        if (equals_ignore_case(choice.label, input) ||
            equals_ignore_case(TableGrid::text(choice.value), input)) {
            // C# FirstOrDefault(...) is { Value: { } picked }: a first match
            // with no value falls through to the kind's parsing.
            if (!std::holds_alternative<std::monostate>(choice.value)) {
                value = choice.value;
                return true;
            }
            break;
        }
    }

    switch (column.kind) {
        case CellKind::Text:
            value = std::string(input);
            return true;
        case CellKind::Float: {
            double parsed = 0.0;
            if (parse_double_invariant(input, parsed)) {
                value = parsed;
                return true;
            }
            break;
        }
        case CellKind::Int:
        case CellKind::Choice: {
            long long parsed = 0;
            if (parse_long_integer(input, parsed)) {
                value = parsed;
                return true;
            }
            break;
        }
    }

    if (column.kind == CellKind::Choice && !column.choices.empty() &&
        std::holds_alternative<std::string>(column.choices.front().value)) {
        value = std::string(input);
        return true;
    }
    return input == "-" && column.kind != CellKind::Text;
}

CellValue TableGrid::cell_of(const retroeng::JsonItem& value,
                             CellKind kind) {
    switch (value.kind()) {
        case retroeng::JsonKind::String:
            return value.as_string();
        case retroeng::JsonKind::Number:
            if (kind == CellKind::Float) {
                return value.as_double();
            }
            return value.as_long();
        default:
            return CellValue{};
    }
}

retroeng::JsonItem TableGrid::json_of(const CellValue& cell) {
    if (const long long* whole = std::get_if<long long>(&cell)) {
        return retroeng::JsonItem(*whole);
    }
    if (const double* real = std::get_if<double>(&cell)) {
        return data::table_schemas::number(*real);
    }
    if (const std::string* value = std::get_if<std::string>(&cell)) {
        return retroeng::JsonItem(*value);
    }
    return retroeng::JsonItem::null();
}

std::vector<Row> TableGrid::copy_rows(const std::vector<Row>& rows) {
    return rows;
}

bool TableGrid::same_row(const Row& a, const Row& b) {
    if (a.size() != b.size()) {
        return false;
    }
    for (std::size_t i = 0; i < a.size(); ++i) {
        if (!same(a[i], b[i])) {
            return false;
        }
    }
    return true;
}

void TableGrid::put_cell(const std::string& key, int column,
                         const CellValue& value) {
    if (Row* found = find_row(key)) {
        found->at(static_cast<std::size_t>(column)) = value;
    }
    if (changed) {
        changed();
    }
}

void TableGrid::put_row(const std::string& key,
                        const std::optional<Row>& replacement) {
    auto at = rows_.end();
    for (auto it = rows_.begin(); it != rows_.end(); ++it) {
        if (key_of(*it) == key) {
            at = it;
            break;
        }
    }
    if (at != rows_.end()) {
        at = rows_.erase(at);
    }
    if (replacement) {
        rows_.insert(at, *replacement);
    }
    if (changed) {
        changed();
    }
}

}  // namespace skynet::editor
