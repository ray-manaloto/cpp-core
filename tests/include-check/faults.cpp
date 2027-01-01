// Not part of the build. CI runs the include check on this file and expects
// both faults: <list> is not needed, and <string> is missing.

#include <list>
#include <vector>

auto names() -> std::vector<std::string> { return {}; }
