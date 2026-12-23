#pragma once
#include "shelf.h"
#include <atomic>
#include <future>

struct Entry {
    string name, value;
    bool enabled = false;
};
using Entries = std::vector<Entry>;
Entries parse_codes(const string &raw,bool gba);
void save_codes(const fs::path &dir,const string &id,const Entries &codes);
Entries load_codes(const fs::path &dir,const string &id);
string artwork_match(const fs::path &dir,const Game &g);
struct Job {
    string kind, key, platform, query, id;
    fs::path dir;
    std::vector<Game> games;
    Entries run(std::atomic_bool &cancel);
};
