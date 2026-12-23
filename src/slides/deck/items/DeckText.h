#ifndef DECKTEXT_H
#define DECKTEXT_H

#include <optional>
#include <string>
#include <vector>

namespace slope {

// Functions on the text of a deck, used by the Documentation panel. They work on a text that is not valid yaml yet.
namespace DeckText {

// A key of an item, with the range of its value in the text.
struct Key {
    std::string name;
    size_t begin = 0, value_begin = 0, value_end = 0;
};

// An item "- type: ..." of the deck.
struct Item {
    // Type of the item, empty when the first key is not a known type.
    std::string type;
    // Range of the item in the text, without the empty lines after it.
    size_t begin = 0, end = 0;
    // Column of the dash, and column of the keys.
    int dash = 0, indent = 0;
    std::vector<Key> keys;

    // Keys written inside the value of an arrow.
    std::vector<Key> inner;
    // True when they are written as {from: a, to: b}. `inner_end` is then the place of the closing brace.
    bool braces = false;
    // Column of the inner keys, or -1 when there are none.
    int inner_indent = -1;
    size_t inner_end = 0;

    // Key under the cursor, empty on an empty line.
    std::string at_cursor;

    const Key* find(const std::string& name) const;
};

// Item that contains the cursor, the smallest one when they are nested.
std::optional<Item> itemAt(const std::string& text, size_t cursor);

// Replaces the range [begin, end) with `text`, and puts the cursor after it.
struct Edit {
    size_t begin = 0, end = 0;
    std::string text;
};

// Adds a key to an item. When the item has it already, only moves the cursor to its value.
// Without a value, the key is a flag such as only_here.
Edit addKey(const std::string& text, const Item& item, const std::string& key, const std::optional<std::string>& value);
// Changes the value of a key, or adds the key.
Edit setValue(const std::string& text, const Item& item, const std::string& key, const std::string& value);
// Adds the lines of an example after the item at the cursor.
Edit addItem(const std::string& text, size_t cursor, const std::string& example);

// Number of letters to add, remove or change to go from a to b.
int distance(const std::string& a, const std::string& b);
// The name that looks the most like `name`, or an empty string when none does.
std::string closest(const std::string& name, const std::vector<std::string>& names);

} // namespace DeckText

} // namespace slope

#endif // DECKTEXT_H
