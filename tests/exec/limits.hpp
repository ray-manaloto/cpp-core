#pragma once

#include <unistd.h>

#include <csignal>

namespace {
// Bound a hang while waiting for an event that must happen. A deadline that
// distinguishes a lost wake from a real wake must stay short and independent.
constexpr int hang_limit = 30'000;  // milliseconds

void arm_alarm() {
  if (std::signal(SIGALRM, SIG_DFL) == SIG_ERR) _exit(1);
  ::alarm(hang_limit / 1000);
}
}  // namespace
