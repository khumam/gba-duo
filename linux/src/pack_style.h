#pragma once
#include "pack_store.h"

namespace packs::css {
using Style = std::map<string, string>;
using Color = Uint32;
using Declarations = std::vector<std::pair<string, string>>;
string trim(string s);
string unquote(string s);
std::vector<string> split(const string &s, char sep = ' ');
float scalar(const string &s, float fallback = 0);
Color color(string v, Color fallback = 0);
struct Units {
    float w = 538, h = 468, em = 14, rem = 14;
    float resolve(const string &s, float percent = 0, float fallback = 0) const;
};
struct Rule {
    std::vector<string> selector;
    std::shared_ptr<const Declarations> props;
    int rank;
};
struct Sheet {
    std::vector<Rule> rules;
    struct Font {
        string family, file;
        int weight;
        bool italic;
    };
    std::vector<Font> fonts;
    void parse(const string &css, const Units &viewport, const fs::path &base = {}, int depth = 0);
};
Declarations declarations(const string &s);
void set(Style &style, const string &key, const string &value);
bool media(const string &condition, const Units &u);
bool nth(string expr, int index);
string assetUrl(const string &value);
} // namespace packs::css
