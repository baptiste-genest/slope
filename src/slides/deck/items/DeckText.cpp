#include "slides/deck/items/DeckText.h"
#include "slides/deck/items/DeckItem.h"
#include <algorithm>
#include <numeric>
#include <sstream>

namespace slope::DeckText {

namespace {

struct Line {
    size_t begin = 0, end = 0;
    // First character that is not a space, equal to `end` on an empty line.
    size_t first = 0;
    int indent() const { return int(first - begin); }
    bool empty() const { return first == end; }
};

std::vector<Line> linesOf(const std::string& text) {
    std::vector<Line> lines;
    for (size_t b = 0; b <= text.size();) {
        const size_t e = std::min(text.find('\n', b), text.size());
        size_t f = b;
        while (f < e && (text[f] == ' ' || text[f] == '\r'))
            f++;
        lines.push_back({b, e, f});
        b = e + 1;
    }
    return lines;
}

int lineAt(const std::vector<Line>& lines, size_t cursor) {
    int i = 0;
    while (i + 1 < int(lines.size()) && lines[i + 1].begin <= cursor)
        i++;
    return i;
}

bool isDash(const std::string& text, const Line& l) {
    return !l.empty() && text[l.first] == '-' && (l.first + 1 == l.end || text[l.first + 1] == ' ');
}

bool isComment(const std::string& text, const Line& l) { return !l.empty() && text[l.first] == '#'; }

// End of a value that starts at `from`, without the comment and the spaces after it.
size_t valueEnd(const std::string& text, size_t from, size_t end) {
    char quote = 0;
    size_t i = from;
    for (; i < end; i++) {
        const char c = text[i];
        if (quote)
            quote = c == quote ? 0 : quote;
        else if ((c == '"' || c == '\'') && (i == from || std::string(" [{,").find(text[i - 1]) != std::string::npos))
            quote = c;
        else if (c == '#' && i > from && text[i - 1] == ' ')
            break;
    }
    while (i > from && (text[i - 1] == ' ' || text[i - 1] == '\r'))
        i--;
    return i;
}

// Reads "name: value" or a flag "name" in [begin, end).
std::optional<Key> readKey(const std::string& text, size_t begin, size_t end) {
    size_t e = begin;
    while (e < end && (std::isalnum((unsigned char)text[e]) || text[e] == '_' || text[e] == '-' || text[e] == '/'))
        e++;
    if (e == begin)
        return std::nullopt;
    Key k{text.substr(begin, e - begin), begin, e, e};
    if (e < end && text[e] == ':' && (e + 1 == end || text[e + 1] == ' ' || text[e + 1] == '\r')) {
        size_t v = e + 1;
        while (v < end && text[v] == ' ')
            v++;
        k.value_end = valueEnd(text, v, end);
        // an empty value starts just after the ":"
        k.value_begin = k.value_end > v ? v : e + 1;
        k.value_end = std::max(k.value_end, k.value_begin);
        if (k.value_begin == e + 1)
            k.value_end = k.value_begin;
        return k;
    }
    return valueEnd(text, e, end) == e ? std::optional(k) : std::nullopt;
}

// Reads the keys of "{a: 1, b: [2, 3]}" where `open` is the place of the first brace.
void readBraces(const std::string& text, size_t open, size_t limit, Item& item) {
    int depth = 0;
    size_t start = open + 1;
    auto close = [&](size_t at) {
        while (start < at && (text[start] == ' ' || text[start] == '\n'))
            start++;
        if (auto k = readKey(text, start, at))
            item.inner.push_back(*k);
        start = at + 1;
    };
    for (size_t i = open; i < limit; i++) {
        const char c = text[i];
        if (c == '{' || c == '[')
            depth++;
        else if ((c == '}' || c == ']') && --depth == 0) {
            close(i);
            item.braces = true;
            item.inner_end = i;
            return;
        } else if (c == ',' && depth == 1)
            close(i);
    }
    item.inner.clear();
}

std::string typeOf(const std::vector<Key>& keys) {
    json j = json::object();
    for (const Key& k : keys)
        j[k.name] = nullptr;
    try {
        const ItemSpec* spec = findItemSpec(j);
        return spec ? spec->type : "";
    } catch (const std::exception&) {
        // two types in the same item, so the first one is the item
        for (const Key& k : keys)
            for (const auto& spec : itemSpecs())
                if (spec.type == k.name)
                    return k.name;
        return "";
    }
}

Item readItem(const std::string& text, const std::vector<Line>& lines, int at) {
    Item item;
    const Line& head = lines[at];
    item.begin = head.first;
    item.dash = head.indent();
    size_t first = head.first + 1;
    while (first < head.end && text[first] == ' ')
        first++;
    item.indent = first < head.end ? int(first - head.begin) : item.dash + 2;
    item.end = head.end;

    int last = at;
    for (int i = at + 1; i < int(lines.size()); i++) {
        if (lines[i].empty() || isComment(text, lines[i]))
            continue;
        if (lines[i].indent() <= item.dash)
            break;
        last = i;
    }
    item.end = valueEnd(text, lines[last].end, lines[last].end);

    if (auto k = readKey(text, first, head.end))
        item.keys.push_back(*k);
    for (int i = at + 1; i <= last; i++)
        if (!lines[i].empty() && lines[i].indent() == item.indent)
            if (auto k = readKey(text, lines[i].first, lines[i].end))
                item.keys.push_back(*k);
    item.type = typeOf(item.keys);

    if (item.type != "arrow")
        return item;
    const Key* arrow = item.find("arrow");
    if (arrow->value_begin < arrow->value_end) {
        if (text[arrow->value_begin] == '{')
            readBraces(text, arrow->value_begin, item.end, item);
        return item;
    }
    for (int i = at + 1; i <= last; i++) {
        const Line& l = lines[i];
        if (l.empty() || isComment(text, l) || l.begin <= arrow->begin)
            continue;
        if (l.indent() <= item.indent)
            break;
        if (item.inner_indent < 0)
            item.inner_indent = l.indent();
        item.inner_end = l.end;
        if (l.indent() == item.inner_indent)
            if (auto k = readKey(text, l.first, l.end))
                item.inner.push_back(*k);
    }
    return item;
}

} // namespace

const Key* Item::find(const std::string& name) const {
    for (const auto* list : {&keys, &inner})
        for (const Key& k : *list)
            if (k.name == name)
                return &k;
    return nullptr;
}

std::optional<Item> itemAt(const std::string& text, size_t cursor) {
    const auto lines = linesOf(text);
    const int here = lineAt(lines, std::min(cursor, text.size()));
    const Line& line = lines[here];
    std::optional<Item> unknown;
    int level = line.empty() ? int(std::min(cursor, line.end) - line.begin) : line.indent();
    for (int i = here; i >= 0; i--) {
        const Line& l = lines[i];
        if (l.empty() || (isComment(text, l) && i != here) || (i != here && l.indent() >= level))
            continue;
        level = l.indent();
        if (!isDash(text, l))
            continue;
        Item item = readItem(text, lines, i);
        if (item.keys.empty())
            continue;
        if (item.type.empty()) {
            if (!unknown)
                unknown = item;
            continue;
        }
        if (!line.empty()) {
            const Key* best = nullptr;
            for (const auto* list : {&item.keys, &item.inner})
                for (const Key& k : *list)
                    if ((k.begin <= cursor || (k.begin < line.end && !best)) && (!best || k.begin > best->begin))
                        best = &k;
            if (best)
                item.at_cursor = best->name;
        }
        return item;
    }
    return unknown;
}

Edit addKey(const std::string& text, const Item& item, const std::string& key, const std::optional<std::string>& value) {
    if (const Key* k = item.find(key))
        return {k->value_end, k->value_end, ""};
    const std::string written = value ? key + ": " + *value : key;
    if (item.type == "arrow" && arrowFields().count(key)) {
        if (item.braces) {
            size_t at = item.inner_end;
            while (at > 0 && text[at - 1] == ' ')
                at--;
            return {at, at, (item.inner.empty() ? "" : ", ") + written};
        }
        if (item.inner_indent >= 0)
            return {item.inner_end, item.inner_end, "\n" + std::string(item.inner_indent, ' ') + written};
    }
    return {item.end, item.end, "\n" + std::string(item.indent, ' ') + written};
}

Edit setValue(const std::string& text, const Item& item, const std::string& key, const std::string& value) {
    const Key* k = item.find(key);
    if (!k)
        return addKey(text, item, key, value);
    const bool glued = k->value_begin > 0 && text[k->value_begin - 1] == ':';
    size_t end = k->value_end;
    if (glued && end < text.size() && text[end] == ' ')
        end++;
    return {k->value_begin, end, (glued ? " " : "") + value};
}

Edit addItem(const std::string& text, size_t cursor, const std::string& example) {
    const auto lines = linesOf(text);
    const int here = lineAt(lines, std::min(cursor, text.size()));
    int indent = 6;
    size_t at = lines[here].end;
    if (const auto item = itemAt(text, cursor)) {
        indent = item->dash;
        at = item->end;
        if (item->type.empty() && item->keys[0].name == "frame") {
            // goes after the line of the cursor, with the indentation of the first item of the frame
            indent = item->indent + 2;
            for (const Line& l : lines)
                if (l.begin > item->begin && l.begin < item->end && isDash(text, l)) {
                    indent = l.indent();
                    break;
                }
            int i = here;
            while (lines[i].empty() && lines[i].begin > item->begin)
                i--;
            at = lines[i].end;
        }
    }
    std::string added, l;
    std::istringstream in(example);
    while (std::getline(in, l))
        added += "\n" + std::string(indent, ' ') + l;
    return {at, at, added};
}

int distance(const std::string& a, const std::string& b) {
    std::vector<int> row(b.size() + 1);
    std::iota(row.begin(), row.end(), 0);
    for (size_t i = 1; i <= a.size(); i++) {
        int diagonal = row[0];
        row[0] = int(i);
        for (size_t j = 1; j <= b.size(); j++) {
            const int above = row[j];
            row[j] = std::min({above + 1, row[j - 1] + 1, diagonal + (a[i - 1] != b[j - 1])});
            diagonal = above;
        }
    }
    return row.back();
}

std::string closest(const std::string& name, const std::vector<std::string>& names) {
    std::string best;
    // short names accept fewer mistakes
    int least = name.size() >= 5 ? 3 : name.size() >= 3 ? 2 : 1;
    for (const auto& n : names)
        if (const int d = distance(name, n); d < least) {
            least = d;
            best = n;
        }
    return best;
}

} // namespace slope::DeckText
