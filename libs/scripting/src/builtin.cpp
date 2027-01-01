#include "scripting/builtin.h"

namespace scripting {
const std::vector<BuiltIn>& builtIn() {
    static const std::vector<BuiltIn> all = {
#include "builtin.inc"
    };
    return all;
}
}  // namespace scripting
