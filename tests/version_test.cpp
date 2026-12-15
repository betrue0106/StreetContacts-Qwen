// Coherence des versions : src/Version.hpp est la seule source ; le CHANGELOG et le code n'en citent pas d'autre.
#include "../src/Version.hpp"
#include <fstream>
#include <iostream>
#include <regex>
#include <sstream>
#include <string>
#define CHECK(x)                                                                                                       \
    do {                                                                                                               \
        if (!(x)) {                                                                                                    \
            std::cerr << "Failure line " << __LINE__ << ": " #x "\n";                                                  \
            return 1;                                                                                                  \
        }                                                                                                              \
    } while (false)
#ifndef SC_SOURCE_DIR
#define SC_SOURCE_DIR ".."
#endif
static std::string slurp(const std::string& rel) {
    std::ifstream f(std::string(SC_SOURCE_DIR) + "/" + rel, std::ios::binary);
    std::stringstream s;
    s << f.rdbuf();
    return s.str();
}
int main() {
    const std::string v = sc::kVersion;
    CHECK(std::regex_match(v, std::regex(R"(\d+\.\d+\.\d+)")));
    // le CHANGELOG commence par la version courante
    const std::string log = slurp("CHANGELOG.md");
    std::smatch m;
    CHECK(std::regex_search(log, m, std::regex(R"(## \[?(\d+\.\d+\.\d+))")) && m[1] == v);
    // aucun numero de version code en dur ailleurs dans le plugin
    const std::string plugin = slurp("src/plugin.cpp");
    CHECK(!plugin.empty());
    CHECK(!std::regex_search(plugin, std::regex(R"("\d+\.\d+\.\d+")")));
    CHECK(plugin.find("SC53") == std::string::npos);
    std::cout << "version OK (" << v << ")\n";
    return 0;
}
