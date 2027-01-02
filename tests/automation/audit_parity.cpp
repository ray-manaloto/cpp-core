// Parity between the Python audit checkers and cpp-core-audit.

#include <unistd.h>

#include <cstdio>
#include <string>
#include <vector>

#include "cpp-core/automation/process.hpp"

using cpp_core::automation::process_spec;
using cpp_core::automation::run;

static int g_fails = 0;

static auto invoke(std::string const& cwd, std::vector<std::string> argv)
    -> cpp_core::automation::process_result {
  process_spec spec;
  spec.argv = std::move(argv);
  spec.cwd = cwd;
  return run(spec);
}

static auto same(char const* name,
                 cpp_core::automation::process_result const& left,
                 cpp_core::automation::process_result const& right) -> void {
  if (left.exit_code != right.exit_code ||
      left.stdout_str != right.stdout_str ||
      left.stderr_str != right.stderr_str) {
    std::fprintf(
        stderr,
        "PARITY FAIL %s\n  py rc=%d cpp rc=%d\n  py out=[%s]\n  cpp out=[%s]\n"
        "  py err=[%s]\n  cpp err=[%s]\n",
        name, left.exit_code, right.exit_code, left.stdout_str.c_str(),
        right.stdout_str.c_str(), left.stderr_str.c_str(),
        right.stderr_str.c_str());
    ++g_fails;
  } else {
    std::printf("parity ok: %s\n", name);
  }
}

int main(int argc, char** argv) {
  if (argc != 3) {
    std::fputs("usage: audit-parity <repo> <cpp-core-audit>\n", stderr);
    return 2;
  }
  std::string root = argv[1];
  std::string audit = argv[2];
  same("citation check",
       invoke(root, {"python3", "scripts/anchor_citations.py", "--check"}),
       invoke(root, {audit, "anchor", "--check"}));
  same("registry check",
       invoke(root, {"python3", "scripts/audit_index.py", "--check"}),
       invoke(root, {audit, "index", "--check"}));
  same("audit verify", invoke(root, {"python3", "scripts/verify_audit.py"}),
       invoke(root, {audit, "verify"}));
  if (g_fails != 0) {
    std::fprintf(stderr, "%d parity checks failed\n", g_fails);
    return 1;
  }
  std::puts("all audit parity checks passed");
  return 0;
}
