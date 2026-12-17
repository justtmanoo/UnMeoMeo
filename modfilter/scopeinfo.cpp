#include "modfilterinternal.hpp"

namespace unmeo {

void selfReadNames(const std::string& txt, std::set<std::string>& tnames) {
    for (auto& w : splitWords(txt)) tnames.insert(w);
}

}
