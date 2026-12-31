#pragma once

#include <sys/mman.h>
#ifdef __APPLE__
#include <dlfcn.h>
#endif

#include <atomic>

namespace {
namespace address = io::address;
using address::wait_result;
using address::wake_result;

bool never_ready([[maybe_unused]] void* context) noexcept { return false; }

bool received(pair& channel) {
  pollfd p{channel.fd[0], POLLIN, 0};
  char byte{};
  return ::poll(&p, 1, 4000) == 1 && ::read(p.fd, &byte, 1) == 1;
}

bool succeeded(pid_t child) {
  int status{};
  pid_t result{};
  do {
    result = ::waitpid(child, &status, 0);
  } while (result < 0 && errno == EINTR);
  return result == child && WIFEXITED(status) && WEXITSTATUS(status) == 0;
}

// Stop at the transition between the shared-memory store and the kernel wake.
// Another process has to finish the wake before the first one can continue.
bool interrupted_publisher(bool exits) {
  struct shared {
    unsigned word{};
    unsigned neighbor{37};
    unsigned long long lifetime{41};
  };
  void* mapping = ::mmap(nullptr, sizeof(shared), PROT_READ | PROT_WRITE,
                         MAP_ANONYMOUS | MAP_SHARED, -1, 0);
  if (mapping == MAP_FAILED) return false;
  auto* page = new (mapping) shared{};
  bool woke = false;
  bool ok = true;
  // A legitimate pre-park wake returns idle. Require a real kernel wake too.
  for (int i = 0; ok && !woke && i < 4; ++i) {
    pair armed, marked, resume;
    auto reader = spawn();
    if (!reader) {
      auto check = [](void* data) noexcept {
        static_cast<pair*>(data)->send();
        return false;
      };
      auto result = address::wait(page->word, &armed, check, 2'000'000'000);
      _exit(result == wait_result::ready ? 0 : 1);
    }
    if (!received(armed)) {
      (void)succeeded(reader);
      ok = false;
      break;
    }
    auto first = spawn();
    if (!first) {
      unsigned expected = 1;
      if (!std::atomic_ref(page->word).compare_exchange_strong(expected, 2))
        _exit(2);
      if (exits) _exit(0);
      marked.send();
      _exit(received(resume) ? 0 : 3);
    }
    ok = exits ? succeeded(first) : received(marked);
    auto second = address::wake(page->word);
    bool done = succeeded(reader);
    if (!exits) {
      resume.send();
      bool resumed = succeeded(first);
      ok = ok && resumed;
    }
    woke = second == wake_result::sent;
    ok = ok && (woke || second == wake_result::idle) && done && !page->word &&
         page->neighbor == 37 && page->lifetime == 41;
  }
  return ::munmap(mapping, sizeof(shared)) == 0 && ok && woke;
}

suite address_tests = [] {
#ifdef CPP_CORE_TEST_ADDRESS_WAIT
  "the address wait option matches the running implementation"_test = [] {
#if defined(__APPLE__) && CPP_CORE_TEST_ADDRESS_WAIT
    bool const present =
        ::dlsym(RTLD_DEFAULT, "os_sync_wait_on_address_with_timeout") &&
        ::dlsym(RTLD_DEFAULT, "os_sync_wake_by_address_any");
    expect(address::available() == present);
#else
    expect(address::available() == (CPP_CORE_TEST_ADDRESS_WAIT != 0));
#endif
  };
#endif
  if (!address::available()) {
    "disabled address waits leave the word and callback alone"_test = [] {
      unsigned word = 17;
      bool called{};
      auto check = [](void* data) noexcept {
        *static_cast<bool*>(data) = true;
        return false;
      };
      expect(address::wait(word, &called, check, 1) ==
             wait_result::unavailable);
      expect(address::wake(word) == wake_result::unavailable && word == 17u &&
             !called);
    };
    return;
  }

  "a wake without a parked reader reports idle and keeps the changed word"_test =
      [] {
        unsigned word = 1;
        expect(address::wake(word) == wake_result::idle && word == 2u);
        expect(address::wake(word) == wake_result::idle && word == 2u);
      };

  "the waiter rechecks after arming and resets its own word"_test = [] {
    unsigned word{};
    auto check = [](void* data) noexcept {
      return std::atomic_ref(*static_cast<unsigned*>(data)).load() == 1;
    };
    heap_requests = 0;
    count_allocations = true;
    auto idle = address::wake(word);
    auto seen = address::wait(word, &word, check, 1'000'000);
    auto timeout = address::wait(word, nullptr, never_ready, 1'000'000);
    count_allocations = false;
    expect(idle == wake_result::idle && seen == wait_result::ready && !word);
    expect(timeout == wait_result::timed_out && !heap_requests);
    expect(address::wait(word, nullptr, never_ready, 0) == wait_result::failed);
    expect(address::wait(word, nullptr, nullptr, 10) == wait_result::failed &&
           !word);
  };

  "a wake between recheck and park makes the kernel comparison fail"_test = [] {
    struct data {
      unsigned word{};
      bool busy{}, marked{}, taken{};
    } state;
    auto check = [](void* raw) noexcept {
      auto& d = *static_cast<data*>(raw);
      d.busy =
          address::wait(d.word, nullptr, never_ready, 1) == wait_result::busy;
      d.marked = address::wake(d.word) == wake_result::idle &&
                 std::atomic_ref(d.word).load() == 2;
      // The first waiter still owns the word, although its wake has come.
      d.taken =
          address::wait(d.word, nullptr, never_ready, 1) == wait_result::busy &&
          std::atomic_ref(d.word).load() == 2;
      return false;
    };
    expect(address::wait(state.word, &state, check, 1'000'000) ==
           wait_result::ready);
    expect(!state.word && state.busy && state.marked && state.taken);
  };

  "a page fault after the queue check leaves the wait word reusable"_test = [] {
    auto child = spawn();
    if (!child) {
      void* mapping = ::mmap(nullptr, sizeof(unsigned), PROT_READ | PROT_WRITE,
                             MAP_ANONYMOUS | MAP_SHARED, -1, 0);
      if (mapping == MAP_FAILED) _exit(1);
      auto* word = new (mapping) unsigned{};
      auto evict = [](void* page) noexcept {
        // Drop the translation after arming. Do not touch the word again
        // before the kernel compares it. Restore access before returning.
        if (::mprotect(page, sizeof(unsigned), PROT_NONE) ||
            ::mprotect(page, sizeof(unsigned), PROT_READ | PROT_WRITE))
          _exit(2);
        return false;
      };
      auto result = address::wait(*word, word, evict, 10'000'000);
      // Darwin can return EFAULT here. A kernel that faults the page in
      // can instead complete the wait normally.
      if ((result != wait_result::ready && result != wait_result::timed_out) ||
          *word)
        _exit(3);
      auto next = address::wait(*word, nullptr, never_ready, 10'000'000);
      _exit(next == wait_result::timed_out && !*word ? 0 : 4);
    }
    expect(succeeded(child));
  };

  "a paused publisher cannot silence the next process"_test = [] {
    expect(interrupted_publisher(false));
  };
  "a dead publisher cannot silence the next process"_test = [] {
    expect(interrupted_publisher(true));
  };
};
}  // namespace
