// Compare each converted CLI with the original script on the same inputs.

#include <unistd.h>

#include <cstdio>
#include <cstdlib>
#include <filesystem>  // NOLINT(build/c++17)
#include <fstream>
#include <string>
#include <vector>

#include "cpp-core/automation/process.hpp"

namespace fs = std::filesystem;
using cpp_core::automation::process_spec;
using cpp_core::automation::run;

static int g_fails = 0;

static auto slurp(fs::path const& path) -> std::string {
  std::ifstream in{path};
  return std::string{std::istreambuf_iterator<char>{in}, {}};
}

static auto write_file(fs::path const& path, std::string const& text,
                       bool exec = false) -> void {
  fs::create_directories(path.parent_path());
  std::ofstream out{path};
  out << text;
  out.close();
  if (exec) {
    fs::permissions(path, fs::perms::owner_all);
  }
}

struct invocation {
  int exit_code = -1;
  std::string out;
  std::string err;
};

static auto invoke(std::vector<std::string> argv,
                   std::vector<std::pair<std::string, std::string>> env)
    -> invocation {
  process_spec spec;
  spec.argv = std::move(argv);
  spec.set_env = std::move(env);
  auto result = run(spec);
  return {result.exit_code, result.stdout_str, result.stderr_str};
}

static auto same(char const* name, invocation const& a, invocation const& b)
    -> void {
  if (a.exit_code != b.exit_code || a.out != b.out || a.err != b.err) {
    std::fprintf(stderr,
                 "PARITY FAIL %s\n  orig rc=%d cpp rc=%d\n  orig out=[%s]\n  "
                 "cpp out=[%s]\n  orig err=[%s]\n  cpp err=[%s]\n",
                 name, a.exit_code, b.exit_code, a.out.c_str(), b.out.c_str(),
                 a.err.c_str(), b.err.c_str());
    ++g_fails;
  } else {
    std::printf("parity ok: %s\n", name);
  }
}

int main(int argc, char** argv) {
  if (argc != 6) {
    std::fprintf(stderr,
                 "usage: parity <orig-dir> <host-check> <link-patterns> "
                 "<retry> <link-mise>\n");
    return 2;
  }
  fs::path orig = argv[1];
  fs::path host_check = argv[2];
  fs::path link_patterns = argv[3];
  fs::path retry = argv[4];
  fs::path link_mise = argv[5];

  auto tmp = fs::temp_directory_path() /
             ("cpp-core-parity-" + std::to_string(::getpid()));
  fs::remove_all(tmp);
  fs::create_directories(tmp);

  // host_check.sh
  {
    auto o = invoke({"sh", (orig / "host_check.sh").string()},
                    {{"PATH", "/usr/bin:/bin"}});
    auto c = invoke({host_check.string()}, {{"PATH", "/usr/bin:/bin"}});
    same("host_check missing command", o, c);
  }
  {
    auto o =
        invoke({"sh", (orig / "host_check.sh").string(), "sh", "-c", "exit 7"},
               {{"PATH", "/usr/bin:/bin"}, {"DOTFILES_DOCTOR_SCOPE", "repo"}});
    auto c =
        invoke({host_check.string(), "sh", "-c", "exit 7"},
               {{"PATH", "/usr/bin:/bin"}, {"DOTFILES_DOCTOR_SCOPE", "repo"}});
    same("host_check repo skip", o, c);
  }
  {
    auto o =
        invoke({"sh", (orig / "host_check.sh").string(), "sh", "-c", "exit 7"},
               {{"PATH", "/usr/bin:/bin"}, {"DOTFILES_DOCTOR_SCOPE", "full"}});
    auto c =
        invoke({host_check.string(), "sh", "-c", "exit 7"},
               {{"PATH", "/usr/bin:/bin"}, {"DOTFILES_DOCTOR_SCOPE", "full"}});
    same("host_check full runs command", o, c);
  }

  // link-private-patterns.sh
  auto secrets = tmp / "secrets";
  auto home = tmp / "home";
  fs::create_directories(secrets);
  fs::create_directories(home);
  write_file(secrets / "private-patterns", "secret-name\n");
  {
    auto o = invoke(
        {"sh", (orig / "link-private-patterns.sh").string(), secrets.string()},
        {{"HOME", home.string()}, {"PATH", "/usr/bin:/bin"}});
    auto link = home / ".config/agents/private-patterns.txt";
    auto orig_target = fs::read_symlink(link).string();
    fs::remove(link);
    auto c = invoke({link_patterns.string(), secrets.string()},
                    {{"HOME", home.string()}, {"PATH", "/usr/bin:/bin"}});
    auto cpp_target = fs::read_symlink(link).string();
    if (o.exit_code != c.exit_code || orig_target != cpp_target) {
      std::fprintf(stderr, "PARITY FAIL link-private-patterns create\n");
      ++g_fails;
    } else {
      std::puts("parity ok: link-private-patterns create");
    }
  }
  {
    auto o = invoke(
        {"sh", (orig / "link-private-patterns.sh").string(), secrets.string()},
        {{"HOME", home.string()}});
    auto c = invoke({link_patterns.string(), secrets.string()},
                    {{"HOME", home.string()}});
    same("link-private-patterns idempotent", o, c);
  }
  {
    auto keep_home = tmp / "home-keep";
    fs::create_directories(keep_home / ".config/agents");
    write_file(keep_home / ".config/agents/private-patterns.txt", "owner\n");
    auto o = invoke(
        {"sh", (orig / "link-private-patterns.sh").string(), secrets.string()},
        {{"HOME", keep_home.string()}});
    auto c = invoke({link_patterns.string(), secrets.string()},
                    {{"HOME", keep_home.string()}});
    same("link-private-patterns keeps regular file", o, c);
  }

  // retry-on-download-mismatch.sh
  auto stub = tmp / "stub.sh";
  auto counter = tmp / "count";
  auto make_stub = [&](int fail_times, std::string const& message) {
    write_file(counter, "0\n");
    write_file(stub,
               "#!/usr/bin/env bash\n"
               "n=$(($(cat \"" +
                   counter.string() + "\") + 1)); echo \"$n\" > \"" +
                   counter.string() +
                   "\"\n"
                   "if [ \"$n\" -le " +
                   std::to_string(fail_times) + " ]; then echo \"" + message +
                   "\" >&2; exit 7; fi\n"
                   "echo ok\n",
               true);
  };
  auto run_retry_pair = [&](char const* name, int fail_times,
                            std::string const& message, char const* attempts) {
    make_stub(fail_times, message);
    auto o =
        invoke({"bash", (orig / "retry-on-download-mismatch.sh").string(),
                stub.string()},
               {{"PATH", std::string{std::getenv("PATH") ? std::getenv("PATH")
                                                         : "/usr/bin:/bin"}},
                {"DOWNLOAD_RETRY_DELAY", "0"},
                {"DOWNLOAD_RETRY_ATTEMPTS", attempts}});
    auto orig_calls = slurp(counter);
    make_stub(fail_times, message);
    auto c =
        invoke({retry.string(), stub.string()},
               {{"PATH", std::string{std::getenv("PATH") ? std::getenv("PATH")
                                                         : "/usr/bin:/bin"}},
                {"DOWNLOAD_RETRY_DELAY", "0"},
                {"DOWNLOAD_RETRY_ATTEMPTS", attempts}});
    auto cpp_calls = slurp(counter);
    if (o.exit_code != c.exit_code || orig_calls != cpp_calls ||
        o.out != c.out || o.err != c.err) {
      std::fprintf(
          stderr,
          "PARITY FAIL %s orig rc=%d calls=%s cpp rc=%d "
          "calls=%s\norig out=%s\ncpp out=%s\norig err=%s\ncpp err=%s\n",
          name, o.exit_code, orig_calls.c_str(), c.exit_code, cpp_calls.c_str(),
          o.out.c_str(), c.out.c_str(), o.err.c_str(), c.err.c_str());
      ++g_fails;
    } else {
      std::printf("parity ok: %s\n", name);
    }
  };
  std::string mismatch =
      "artifact flint.tar.gz: sha256 is "
      "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa, "
      "the packslip says "
      "bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb";
  run_retry_pair("retry recovers from sha mismatch", 2, mismatch, "4");
  run_retry_pair(
      "retry ignores mise checksum mismatch", 99,
      "Checksum mismatch for file /opt/mise/downloads/x.tar.gz:", "4");
  run_retry_pair("retry unrelated failure", 99, "mise ERROR: tool not found",
                 "4");
  run_retry_pair("retry persistent mismatch", 99, mismatch, "3");
  {
    auto o = invoke(
        {"bash", (orig / "retry-on-download-mismatch.sh").string(), "true"},
        {{"PATH", "/usr/bin:/bin"}, {"DOWNLOAD_RETRY_ATTEMPTS", "0"}});
    auto c =
        invoke({retry.string(), "true"},
               {{"PATH", "/usr/bin:/bin"}, {"DOWNLOAD_RETRY_ATTEMPTS", "0"}});
    same("retry invalid attempts", o, c);
  }

  // link-mise-fallback.sh: rewrite the original paths the way the Python tests
  // do.
  {
    auto guest = tmp / "guest";
    auto ghome = guest / "home";
    auto opt = guest / "opt";
    auto etc = guest / "etc";
    fs::create_directories(ghome / ".local/share/mise");
    fs::create_directories(opt);
    fs::create_directories(etc);
    write_file(etc / "miserc.toml", "env = [\"container\"]\n");
    auto script = slurp(orig / "link-mise-fallback.sh");
    auto replace_all = [](std::string text, std::string const& from,
                          std::string const& to) {
      std::size_t pos = 0;
      while ((pos = text.find(from, pos)) != std::string::npos) {
        text.replace(pos, from.size(), to);
        pos += to.size();
      }
      return text;
    };
    script = replace_all(script, "/opt/mise", opt.string());
    script = replace_all(script, "/etc/mise", etc.string());
    auto rewritten = guest / "link-mise-fallback.sh";
    write_file(rewritten, script, true);
    auto o =
        invoke({"sh", rewritten.string()}, {{"HOME", ghome.string()},
                                            {"PATH", "/usr/bin:/bin"},
                                            {"MISE_DATA_DIR", opt.string()}});
    auto orig_link = fs::read_symlink(ghome / ".local/share/mise").string();
    fs::remove(ghome / ".local/share/mise");
    fs::create_directories(ghome / ".local/share/mise");
    auto c =
        invoke({link_mise.string()}, {{"HOME", ghome.string()},
                                      {"PATH", "/usr/bin:/bin"},
                                      {"MISE_DATA_DIR", opt.string()},
                                      {"CPP_CORE_MISE_DATA_DIR", opt.string()},
                                      {"CPP_CORE_MISE_ETC", etc.string()}});
    auto cpp_link = fs::read_symlink(ghome / ".local/share/mise").string();
    if (o.exit_code != c.exit_code || orig_link != cpp_link) {
      std::fprintf(stderr,
                   "PARITY FAIL link-mise-fallback orig rc=%d cpp rc=%d "
                   "orig=%s cpp=%s\nstderr o=%s c=%s\n",
                   o.exit_code, c.exit_code, orig_link.c_str(),
                   cpp_link.c_str(), o.err.c_str(), c.err.c_str());
      ++g_fails;
    } else {
      std::puts("parity ok: link-mise-fallback empty dir");
    }
  }

  // Error cases: missing argument, absent source, wrong data dir, missing
  // miserc, and a non-empty fallback directory.
  {
    auto o = invoke({"sh", (orig / "link-private-patterns.sh").string()},
                    {{"HOME", home.string()}, {"PATH", "/usr/bin:/bin"}});
    auto c = invoke({link_patterns.string()},
                    {{"HOME", home.string()}, {"PATH", "/usr/bin:/bin"}});
    // Expected difference, this case only. The binary exits 2 and prints the
    // usage sentence. The original script exits 2 under dash and 1 under the
    // macOS /bin/sh, and that shell prefixes the usage sentence with the
    // script path and line. No other case treats a stderr prefix as a match.
    auto usage =
        std::string{"usage: link-private-patterns.sh <agent-secrets dir>\n"};
    bool expected_stderr =
        c.err == usage && o.err.size() > usage.size() &&
        o.err.compare(o.err.size() - usage.size(), usage.size(), usage) == 0;
    bool expected_exit =
        c.exit_code == 2 && (o.exit_code == 1 || o.exit_code == 2);
    if (!expected_exit || o.out != c.out || !expected_stderr) {
      std::fprintf(stderr,
                   "PARITY FAIL link-private-patterns missing argument\n"
                   "  orig rc=%d cpp rc=%d\n  orig err=[%s]\n  cpp err=[%s]\n",
                   o.exit_code, c.exit_code, o.err.c_str(), c.err.c_str());
      ++g_fails;
    } else {
      std::puts("parity ok: link-private-patterns missing argument");
    }
  }
  {
    auto empty = tmp / "empty-secrets";
    fs::create_directories(empty);
    auto miss_home = tmp / "home-miss";
    fs::create_directories(miss_home);
    auto o = invoke(
        {"sh", (orig / "link-private-patterns.sh").string(), empty.string()},
        {{"HOME", miss_home.string()}, {"PATH", "/usr/bin:/bin"}});
    auto c = invoke({link_patterns.string(), empty.string()},
                    {{"HOME", miss_home.string()}, {"PATH", "/usr/bin:/bin"}});
    auto linked = fs::exists(miss_home / ".config/agents/private-patterns.txt");
    if (o.exit_code != c.exit_code || o.out != c.out || o.err != c.err ||
        linked) {
      std::fprintf(stderr, "PARITY FAIL link-private-patterns absent source\n");
      ++g_fails;
    } else {
      std::puts("parity ok: link-private-patterns absent source");
    }
  }
  {
    auto guest = tmp / "guest-skip";
    auto ghome = guest / "home";
    fs::create_directories(ghome);
    auto script = slurp(orig / "link-mise-fallback.sh");
    auto rewritten = guest / "link-mise-fallback.sh";
    write_file(rewritten, script, true);
    auto o = invoke({"sh", rewritten.string()},
                    {{"HOME", ghome.string()},
                     {"PATH", "/usr/bin:/bin"},
                     {"MISE_DATA_DIR", "/somewhere-else"}});
    auto c =
        invoke({link_mise.string()}, {{"HOME", ghome.string()},
                                      {"PATH", "/usr/bin:/bin"},
                                      {"MISE_DATA_DIR", "/somewhere-else"},
                                      {"CPP_CORE_MISE_DATA_DIR", "/opt/mise"}});
    same("link-mise-fallback other data dir", o, c);
  }
  {
    auto guest = tmp / "guest-nomiserc";
    auto ghome = guest / "home";
    auto opt = guest / "opt";
    auto etc = guest / "etc";
    fs::create_directories(ghome / ".local/share/mise");
    fs::create_directories(opt);
    fs::create_directories(etc);
    auto script = slurp(orig / "link-mise-fallback.sh");
    auto replace_all = [](std::string text, std::string const& from,
                          std::string const& to) {
      std::size_t pos = 0;
      while ((pos = text.find(from, pos)) != std::string::npos) {
        text.replace(pos, from.size(), to);
        pos += to.size();
      }
      return text;
    };
    script = replace_all(script, "/opt/mise", opt.string());
    script = replace_all(script, "/etc/mise", etc.string());
    auto rewritten = guest / "link-mise-fallback.sh";
    write_file(rewritten, script, true);
    auto o =
        invoke({"sh", rewritten.string()}, {{"HOME", ghome.string()},
                                            {"PATH", "/usr/bin:/bin"},
                                            {"MISE_DATA_DIR", opt.string()}});
    auto c =
        invoke({link_mise.string()}, {{"HOME", ghome.string()},
                                      {"PATH", "/usr/bin:/bin"},
                                      {"MISE_DATA_DIR", opt.string()},
                                      {"CPP_CORE_MISE_DATA_DIR", opt.string()},
                                      {"CPP_CORE_MISE_ETC", etc.string()}});
    auto still_dir = fs::is_directory(ghome / ".local/share/mise") &&
                     !fs::is_symlink(ghome / ".local/share/mise");
    if (o.exit_code != c.exit_code || o.out != c.out || o.err != c.err ||
        !still_dir) {
      std::fprintf(stderr,
                   "PARITY FAIL link-mise-fallback missing miserc\n"
                   "orig rc=%d cpp rc=%d\norig err=%s\ncpp err=%s\n",
                   o.exit_code, c.exit_code, o.err.c_str(), c.err.c_str());
      ++g_fails;
    } else {
      std::puts("parity ok: link-mise-fallback missing miserc");
    }
  }
  {
    auto guest = tmp / "guest-full";
    auto ghome = guest / "home";
    auto opt = guest / "opt";
    auto etc = guest / "etc";
    fs::create_directories(ghome / ".local/share/mise");
    write_file(ghome / ".local/share/mise/kept", "x\n");
    fs::create_directories(opt);
    fs::create_directories(etc);
    write_file(etc / "miserc.toml", "env = [\"container\"]\n");
    auto script = slurp(orig / "link-mise-fallback.sh");
    auto replace_all = [](std::string text, std::string const& from,
                          std::string const& to) {
      std::size_t pos = 0;
      while ((pos = text.find(from, pos)) != std::string::npos) {
        text.replace(pos, from.size(), to);
        pos += to.size();
      }
      return text;
    };
    script = replace_all(script, "/opt/mise", opt.string());
    script = replace_all(script, "/etc/mise", etc.string());
    auto rewritten = guest / "link-mise-fallback.sh";
    write_file(rewritten, script, true);
    auto o =
        invoke({"sh", rewritten.string()}, {{"HOME", ghome.string()},
                                            {"PATH", "/usr/bin:/bin"},
                                            {"MISE_DATA_DIR", opt.string()}});
    auto c =
        invoke({link_mise.string()}, {{"HOME", ghome.string()},
                                      {"PATH", "/usr/bin:/bin"},
                                      {"MISE_DATA_DIR", opt.string()},
                                      {"CPP_CORE_MISE_DATA_DIR", opt.string()},
                                      {"CPP_CORE_MISE_ETC", etc.string()}});
    auto kept = fs::exists(ghome / ".local/share/mise/kept");
    if (o.exit_code != c.exit_code || o.out != c.out || o.err != c.err ||
        !kept) {
      std::fprintf(stderr,
                   "PARITY FAIL link-mise-fallback non-empty dir\n"
                   "orig rc=%d cpp rc=%d\norig err=%s\ncpp err=%s\n",
                   o.exit_code, c.exit_code, o.err.c_str(), c.err.c_str());
      ++g_fails;
    } else {
      std::puts("parity ok: link-mise-fallback non-empty dir");
    }
  }

  fs::remove_all(tmp);
  if (g_fails != 0) {
    std::fprintf(stderr, "%d parity checks failed\n", g_fails);
    return 1;
  }
  std::puts("all parity checks passed");
  return 0;
}
