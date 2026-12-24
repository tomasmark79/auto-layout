#include "AutoLayoutLib/Adapters/WtypeTextInjector.hpp"

#if defined(__linux__)
#include <fcntl.h>
#include <sys/wait.h>
#include <unistd.h>
#endif

namespace autolayout::adapters {

  namespace {

    struct AtomicFlagGuard {
      std::atomic<bool> *flag{nullptr};
      explicit AtomicFlagGuard(std::atomic<bool> *f) : flag(f) {
        if (flag != nullptr) {
          flag->store(true);
        }
      }
      ~AtomicFlagGuard() {
        if (flag != nullptr) {
          flag->store(false);
        }
      }
      AtomicFlagGuard(const AtomicFlagGuard &) = delete;
      AtomicFlagGuard &operator=(const AtomicFlagGuard &) = delete;
    };

  } // namespace

  WtypeTextInjector::WtypeTextInjector(GenerationValidator validator,
                                       std::atomic<bool> *injectingFlag)
      : validator_(std::move(validator)), injectingFlag_(injectingFlag) {}

  std::vector<std::string> WtypeTextInjector::buildArgv(std::size_t deleteCodepoints,
                                                        std::string_view replacement) {
    std::vector<std::string> args;
    args.reserve(3 + (deleteCodepoints * 2));
    args.emplace_back("wtype");
    for (std::size_t i = 0; i < deleteCodepoints; ++i) {
      args.emplace_back("-k");
      args.emplace_back("BackSpace");
    }
    args.emplace_back("--");
    args.emplace_back(replacement);
    return args;
  }

  bool WtypeTextInjector::supportsAtomicCommit() const noexcept {
    return false;
  }

  bool WtypeTextInjector::replaceSurroundingText(std::size_t deleteCodepoints,
                                                 std::string_view replacement,
                                                 std::uint64_t expectedGenerationId) {
    if (validator_ && !validator_(expectedGenerationId)) {
      return false;
    }

#if !defined(__linux__)
    (void)deleteCodepoints;
    (void)replacement;
    return false;
#else
    AtomicFlagGuard guard(injectingFlag_);
    const auto args = buildArgv(deleteCodepoints, replacement);

    std::vector<char *> argv;
    argv.reserve(args.size() + 1);
    for (const auto &s : args) {
      argv.push_back(const_cast<char *>(s.c_str()));
    }
    argv.push_back(nullptr);

    const pid_t pid = ::fork();
    if (pid < 0) {
      return false;
    }
    if (pid == 0) {
      const int devNull = ::open("/dev/null", O_WRONLY);
      if (devNull >= 0) {
        ::dup2(devNull, STDERR_FILENO);
        ::close(devNull);
      }
      ::execvp("wtype", argv.data());
      _exit(127);
    }

    int status = 0;
    ::waitpid(pid, &status, 0);
    return WIFEXITED(status) && WEXITSTATUS(status) == 0;
#endif
  }

} // namespace autolayout::adapters
