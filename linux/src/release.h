#pragma once
#include "providers.h"
namespace release {
struct Asset {
    string tag, url, sha256;
    bool available() const { return !url.empty(); }
};
fs::path runningImage();
string filename();
Asset select(const string &metadata);
void replaceImage(const fs::path &, const string &bytes, const string &expected);
} // namespace release
