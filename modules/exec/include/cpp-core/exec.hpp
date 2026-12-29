#pragma once

// Include headers before importing the module so GCC does not merge header
// declarations after a module import.
#include <stdexec/execution.hpp>

#include <optional>
#include <type_traits>
#include <utility>

// Keep standard headers out of the module interface.
import com.rsm.exec;

namespace com::rsm::exec {

namespace execution = ::stdexec;

// A source is a small, copyable wait description. Its wake() must be callable
// on a const source from another thread, even before start() and during delivery.
template <class Source> struct sender {
  using sender_concept = execution::sender_tag;
  using completion_signatures =
    execution::completion_signatures<execution::set_value_t(), execution::set_error_t(error),
                                     execution::set_stopped_t()>;
  Source source;

  template <class Receiver> struct operation : completion {
    using operation_state_concept = execution::operation_state_tag;

    struct interrupt {
      Source const *source;
      void operator()() const noexcept { source->wake(); }
    };

    using token = execution::stop_token_of_t<execution::env_of_t<Receiver>>;
    Source source;
    Receiver receiver;
    std::optional<execution::stop_callback_for_t<token, interrupt>> callback;

    static bool stopped(completion *state) noexcept {
      auto &self = *static_cast<operation *>(state);
      return execution::get_stop_token(execution::get_env(self.receiver)).stop_requested();
    }

    static void finish(completion *state, error result) noexcept {
      auto &self = *static_cast<operation *>(state);
      self.callback.reset(); // A later stop cannot touch this source.
      if (result == error::cancelled) {
        execution::set_stopped(std::move(self.receiver));
      } else if (result != error::none) {
        execution::set_error(std::move(self.receiver), result);
      } else {
        execution::set_value(std::move(self.receiver));
      }
    }

    void start() noexcept {
      auto stop = execution::get_stop_token(execution::get_env(receiver));
      callback.emplace(stop, interrupt{&source});
      if (stop.stop_requested()) {
        finish(this, error::cancelled);
        return;
      }
      source.start(*this);
    }
  };

  template <execution::receiver Receiver> auto connect(Receiver receiver) const
    noexcept(std::is_nothrow_copy_constructible_v<Source> &&
             std::is_nothrow_move_constructible_v<Receiver>) -> operation<Receiver> {
    using state = operation<Receiver>;
    return {{state::finish, state::stopped}, source, std::move(receiver), {}};
  }
};

} // namespace com::rsm::exec
