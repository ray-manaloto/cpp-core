// Parity for the smaller phase-2 batch 1 helpers.

#include <unistd.h>

#include <cstdio>
#include <filesystem>  // NOLINT(build/c++17)
#include <fstream>
#include <string>
#include <vector>

#include "cpp-core/automation/cli.hpp"
#include "cpp-core/automation/process.hpp"

using cpp_core::automation::process_spec;
using cpp_core::automation::run;

static int g_fails = 0;

static auto invoke(std::vector<std::string> argv,
                   std::vector<std::pair<std::string, std::string>> env = {})
    -> cpp_core::automation::process_result {
  process_spec spec;
  spec.argv = std::move(argv);
  spec.set_env = std::move(env);
  return run(spec);
}

static auto same(char const* name,
                 cpp_core::automation::process_result const& a,
                 cpp_core::automation::process_result const& b) -> void {
  if (a.exit_code != b.exit_code || a.stdout_str != b.stdout_str ||
      a.stderr_str != b.stderr_str) {
    std::fprintf(stderr,
                 "PARITY FAIL %s\n orig rc=%d cpp rc=%d\n out o=[%s] c=[%s]\n "
                 "err o=[%s] c=[%s]\n",
                 name, a.exit_code, b.exit_code, a.stdout_str.c_str(),
                 b.stdout_str.c_str(), a.stderr_str.c_str(),
                 b.stderr_str.c_str());
    ++g_fails;
  } else {
    std::printf("parity ok: %s\n", name);
  }
}

int main(int argc, char** argv) {
  if (argc != 17) {
    std::fputs(
        "usage: helpers-parity <orig> <venv> <pc-host> <flags> <apt> "
        "<agentsview> <secret> <guest-rc> <rollback> <host-role> "
        "<guest-state> <pc-docker> <guest-state-check> <git-hooks> "
        "<maintenance> <workspace>\n",
        stderr);
    return 2;
  }
  std::string orig = argv[1];

  same("venv missing",
       invoke({"bash", "-c", "source \"$1\"; need_venv demo", "venv",
               orig + "/venv.sh"},
              {{"PATH", "/usr/bin:/bin"}, {"HOME", "/tmp"}}),
       invoke({argv[2], "need", "demo", "/tmp/cpp-core-missing-repo"},
              {{"PATH", "/usr/bin:/bin"}, {"HOME", "/tmp"}}));

  same("pc on-host false",
       invoke({"bash", "-c", "source \"$1\"; pc_on_host", "pc",
               orig + "/pc-host.sh"},
              {{"PATH", "/usr/bin:/bin"}, {"MISE_ENV", "container"}}),
       invoke({argv[3], "on-host"},
              {{"PATH", "/usr/bin:/bin"}, {"MISE_ENV", "container"}}));
  same("pc on-host true",
       invoke({"bash", "-c", "source \"$1\"; pc_on_host", "pc",
               orig + "/pc-host.sh"},
              {{"PATH", "/usr/bin:/bin"}, {"MISE_ENV", "linux,pc"}}),
       invoke({argv[3], "on-host"},
              {{"PATH", "/usr/bin:/bin"}, {"MISE_ENV", "linux,pc"}}));

  auto flags_orig = invoke({"bash", "-c",
                            "source \"$1\"; guest_run_flags pc guest1; printf "
                            "'%s\\n' \"${guest_flags[@]}\"",
                            "flags", orig + "/guest-run-flags.sh"});
  same("guest flags pc", flags_orig, invoke({argv[4], "pc", "guest1"}));
  same("guest flags bad",
       invoke({"bash", "-c", "source \"$1\"; guest_run_flags nope", "flags",
               orig + "/guest-run-flags.sh"}),
       invoke({argv[4], "nope"}));

  same("apt cache unreachable",
       invoke({"bash", "-c", "source \"$1\"; pc_apt_cache_url 127.0.0.1", "apt",
               orig + "/apt-cache-host.sh"}),
       invoke({argv[5], "127.0.0.1"}));

  same("agentsview version",
       invoke({"bash", "-c", "source \"$1\"; agentsview_version_key \"$2\"",
               "av", orig + "/agentsview-bin.sh", "agentsview 0.52.0"}),
       invoke({argv[6], "version-key", "agentsview 0.52.0"}));

  same("secret no fnox",
       invoke({"bash", "-c", "source \"$1\"; clear_fnox_daemon_cache", "sec",
               orig + "/secret-helpers.sh"},
              {{"PATH", "/usr/bin:/bin"}, {"HOME", "/tmp"}}),
       invoke({argv[7], "clear-fnox-daemon-cache"},
              {{"PATH", "/usr/bin:/bin"}, {"HOME", "/tmp"}}));

  same("guest rc quote",
       invoke({"bash", "-c", "source \"$1\"; guest_rc_shell_quote \"$2\"", "rc",
               orig + "/guest-rc.sh", "a'b"}),
       invoke({argv[8], "shell-quote", "a'b"}));
  same("guest rc launch",
       invoke({"bash", "-c", "source \"$1\"; guest_rc_launch name", "rc",
               orig + "/guest-rc.sh"}),
       invoke({argv[8], "launch", "name"}));
  same("host role",
       invoke({"bash", "-c", "source \"$1\"; host_role demo", "role",
               orig + "/maintenance-containers.sh"},
              {{"PATH", "/usr/bin:/bin"}, {"HOME", "/tmp"}}),
       invoke({argv[10], "demo"},
              {{"PATH", "/usr/bin:/bin"}, {"HOME", "/tmp"}}));

  same("guest rc login probe",
       invoke({"bash", "-c", "source \"$1\"; guest_rc_login_probe", "rc",
               orig + "/guest-rc.sh"}),
       invoke({argv[8], "login-probe"}));

  same("guest applied binds empty",
       invoke({"bash", "-c",
               "printf '%s' '{}' | { source \"$1\"; guest_applied_binds; }",
               "gs", orig + "/guest-state.sh"}),
       invoke({"bash", "-c", "printf '%s' '{}' | \"$1\" applied-binds", "gs",
               argv[11]}));

  {
    auto dir = std::filesystem::temp_directory_path() /
               ("cpp-core-pc-docker-" + std::to_string(::getpid()));
    std::filesystem::create_directories(dir);
    auto docker = dir / "docker";
    {
      std::ofstream out{docker};
      out << "#!/bin/sh\n"
             "printf '%s\\n' "
             "'{\"Id\":"
             "\"aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"
             "aaaaaaa\",\"Name\":\"/proj-demo\",\"Running\":true,\"Project\":"
             "\"org/demo\",\"Mounts\":[{\"Destination\":\"/guest/.claude\","
             "\"Type\":\"volume\",\"RW\":true,\"Name\":\"proj-demo-claude\"}]}'"
             "\n";
    }
    std::filesystem::permissions(docker, std::filesystem::perms::owner_all);
    auto path = dir.string() + ":" +
                cpp_core::automation::env_or("PATH", "/usr/bin:/bin");
    same("pc docker login id",
         invoke({"bash", "-c",
                 "host=pc; source \"$1\"; project_login_id org/demo claude",
                 "pd", orig + "/pc-docker-home.sh"},
                {{"PATH", path}, {"GUEST_HOME", "/guest"}}),
         invoke({argv[12], "login-id", "pc", "org/demo", "claude", "/guest"},
                {{"PATH", path}}));
    std::filesystem::remove_all(dir);
  }

  same("guest state skip",
       invoke({"bash", orig + "/guest-state-check.sh", "binds"}),
       invoke({argv[13], "binds"}));
  same("git hooks HK=0",
       invoke({"bash", orig + "/git-hooks-effective.sh"},
              {{"PATH", "/usr/bin:/bin"}, {"HK", "0"}, {"HOME", "/tmp"}}),
       invoke({argv[14]},
              {{"PATH", "/usr/bin:/bin"}, {"HK", "0"}, {"HOME", "/tmp"}}));
  same("maintenance no docker",
       invoke(
           {"bash", "-c", "source \"$1\"; run_container_checks demo desc 5 pc",
            "m", orig + "/maintenance-containers.sh"},
           {{"PATH", "/usr/bin:/bin"}}),
       invoke({argv[15], "run-container-checks", "demo", "desc", "5", "pc",
               "--", "true"},
              {{"PATH", "/usr/bin:/bin"}}));
  same(
      "workspace bad project",
      invoke({"bash", "-c",
              "usage_project=bad target=pc slug_repo=ray-manaloto/dotfiles-v2; "
              "source \"$1\"",
              "w", orig + "/project-workspace.sh"},
             {{"PATH", "/usr/bin:/bin"}}),
      invoke({argv[16], "identity"},
             {{"PATH", "/usr/bin:/bin"},
              {"usage_project", "bad"},
              {"target", "pc"},
              {"slug_repo", "ray-manaloto/dotfiles-v2"}}));

  same("guest rc bad name",
       invoke({"bash", "-c",
               "source \"$1\"; guest_rc_check_name task 'bad name'", "rc",
               orig + "/guest-rc.sh"}),
       invoke({argv[8], "check-name", "task", "bad name"}));

  if (g_fails != 0) {
    std::fprintf(stderr, "%d parity checks failed\n", g_fails);
    return 1;
  }
  std::puts("all helper parity checks passed");
  return 0;
}
