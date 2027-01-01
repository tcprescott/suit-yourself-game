// c++ -std=c++17 -I recomp/runtime/include recomp/tests/mod_text.cpp -o /tmp/mod_text && /tmp/mod_text
#include <cstdio>

#include "fs_mod_text.h"

int main() {
    struct Case { const char* original; const char* text; const char* clean; };
    const Case cases[] = {
        {"Roll the die", "Throw it!", "Throw it!"},
        {"<Face_2>Hi <turnpl>", "<Face_2>Bye <turnpl><g>", "<Face_2>Bye <turnpl>"},
        {"a", "one\ntwo<n>three", "one<n>two<n>three"},
        {"a", "open <Face_2 without an end", "open "},
        {"<g>", "<<g>>x", "x"},
        {"a", "caf\xC3\xA9 \xE2\x82\xAC", "caf\xC3\xA9 \xE2\x82\xAC"},
        {"a", "x\xC3", "x"},
        {"a", "x\xE2\x82", "x"},
        {"a", "\xF0\x9F\x98\x80y\xED\xA0\x80\x01\x7F>", "y"},
        {"a", "", ""},
    };
    int failures = 0;
    for (const auto& c : cases) {
        const std::string clean = FsModText::Clean(c.original, c.text);
        if (clean == c.clean) continue;
        ++failures;
        std::printf("FAIL \"%s\" gave \"%s\"\n", c.text, clean.c_str());
    }
    std::printf("%d failures\n", failures);
    return failures != 0;
}
