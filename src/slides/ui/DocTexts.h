#pragma once

#include <map>
#include <string>
#include <utility>
#include <vector>

namespace slope {

struct ItemSpec;

// Texts of the Documentation panel, read from the yaml files of Options::DocPath.
// See src/docs/README.md for the format of the files.
struct DocTexts {
    // Text of a key, or value of an item.
    struct Key {
        std::string name;
        // What to write after the key. Empty for a flag.
        std::string takes;
        std::string by_default;
        std::string does;
        // Kind of the names to suggest, see ProjectNames.
        std::string names;

        // What a click on this key of an item writes after it.
        std::string start(const std::string& item) const;
    };

    struct Item {
        Key value;
        std::string does, example;
        std::vector<Key> keys;
    };

    // A title and its rows, each one a name and a text.
    struct Section {
        std::string title;
        std::vector<std::pair<std::string, std::string>> rows;
        // Advice shown above the rows, and an example shown below them. Both can be empty.
        std::string about, example;
    };

    struct Page {
        std::vector<Section> sections;
        std::string example;
        // Text of a name in a section, empty when there is none.
        const std::string& of(const std::string& section, const std::string& name) const;
    };

    std::map<std::string, Item> items;
    // Keys that the items share.
    std::vector<Key> screen, scene;
    // Keys of the deck outside of the items.
    std::vector<Key> file, frame, marks, config;
    std::string example;
    Page shader, snippet, stdlib, python, cpp;
    // Why a file could not be read, empty when all is fine.
    std::string error;

    // The texts, read again when a file changes.
    static const DocTexts& get();

    // The text of a key of an item, or null. Keys shared by several items are found too.
    const Key* find(const ItemSpec& spec, const std::string& key) const;
    // Every key that an item accepts, its own keys first.
    std::vector<const Key*> keysOf(const ItemSpec& spec) const;
};

} // namespace slope
