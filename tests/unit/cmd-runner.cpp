#include "CmdRunner.h"

#include <cassert>
#include <cerrno>
#include <unistd.h>

int main() {
  alarm(15); // A descriptor leak or sequential pipeline launch must fail.
  CmdRunner runner("/");
  auto produce = [&]() {
    return runner.runInChild([]() {
      char buffer[4096] = {};
      for (int i = 0; i < 256; ++i) {
        size_t sent = 0;
        while (sent < sizeof(buffer)) {
          const auto n = write(STDOUT_FILENO, buffer + sent,
                               sizeof(buffer) - sent);
          if (n < 0 && errno == EINTR) continue;
          if (n <= 0) return 1;
          sent += n;
        }
      }
      return 0;
    });
  };
  auto copy = [&]() {
    return runner.runCmd({Value::string("cat")});
  };
  auto consume = []() {
    char buffer[4096];
    size_t total = 0;
    for (;;) {
      const auto n = read(STDIN_FILENO, buffer, sizeof(buffer));
      if (n < 0 && errno == EINTR) continue;
      if (n < 0) return 2;
      if (n == 0) break;
      total += n;
    }
    return total == 1024 * 1024 ? 37 : 3;
  };
  assert(runner.runPipeline({produce, copy, copy, consume}) == 37);
  // An early consumer exit must release readers so producers can finish.
  assert(runner.runPipeline({produce, copy, []() { return 0; }}) == 0);
  assert(runner.runPipeline({[]() { return 7; },
                             []() { return 0; }}) == 0);
  assert(runner.runPipeline({[]() { return 0; },
                             []() { return 9; }}) == 9);
  const auto captured = runner.capture([&]() {
    return runner.runPipeline({produce, copy});
  });
  assert(captured.status == 0);
  assert(captured.output == std::string(1024 * 1024, '\0'));
  const auto failed = runner.capture([]() {
    assert(write(STDOUT_FILENO, "text\n\n", 6) == 6);
    return 7;
  });
  assert(failed.status == 7);
  assert(failed.output == "text\n\n"); // The runner does not trim output.
  const auto empty = runner.capture([]() { return 0; });
  assert(empty.output.empty() && empty.status == 0);
  alarm(0);
}
