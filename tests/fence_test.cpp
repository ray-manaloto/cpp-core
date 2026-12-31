// The model in exec/protocol.hpp shows why both notification fences are needed.
// These cases check that the library still has them, in the right place. This
// target compiles loop.cpp and bell.cpp with the header in exec/fences, which
// reports each fence before it runs. No missed wake is needed to see a fault.
#include <atomic>
#include <cpp-core/exec.hpp>
#include <cstdint>
#include <ut/ut.hpp>

namespace {
constexpr auto life = 1ULL << 40;
constexpr auto stamp = life | 1;

struct page {
  std::uint64_t flag{life};
  int looks{};
  bool fenced{};
};

// The page under test, and what its flag held at the latest full fence.
page* watched{};
int fences{};
std::uint64_t flag_at_fence{};

void watch(page& p) {
  watched = &p;
  fences = 0;
  flag_at_fence = 0;
}
}  // namespace

std::memory_order observed_fence(std::memory_order order) noexcept {
  if (watched && order == std::memory_order_seq_cst) {
    ++fences;
    flag_at_fence = std::atomic_ref(watched->flag).load();
  }
  return order;
}

namespace {
using namespace ut;
namespace io = com::rsm::exec;

suite fence_tests = [] {
  "a reader has a full fence between arming and its second look"_test = [] {
    page p;
    io::loop reactor({.followers = 1});
    auto who = reactor.follow(&p, p.flag);
    auto look = [](void* raw) noexcept {
      auto& self = *static_cast<page*>(raw);
      ++self.looks;
      self.fenced = fences > 0 && flag_at_fence == stamp;
      return false;
    };
    io::completion ignore{[](io::completion*, io::error) noexcept {},
                          [](io::completion*) noexcept { return false; }};
    watch(p);
    reactor.wait(who.key, stamp, look).start(ignore);
    watched = nullptr;
    expect(who.result == io::error::none && p.looks == 1 && p.flag == stamp);
    expect(p.fenced);
    reactor.close();
  };

  "a publisher has a full fence before its first lookup"_test = [] {
    page p;
    auto read = [](void* raw, unsigned) noexcept -> io::bell::target {
      auto& self = *static_cast<page*>(raw);
      if (!self.looks++) self.fenced = fences > 0;
      return {&self.flag, 1, 0};
    };
    watch(p);
    bool complete = io::bell::notify_all(&p, 1, read);
    watched = nullptr;
    expect(complete && p.looks == 1);
    expect(p.fenced);
  };
};
}  // namespace

int main() {}
