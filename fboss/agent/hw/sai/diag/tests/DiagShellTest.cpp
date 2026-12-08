// Copyright (c) Meta Platforms, Inc. and affiliates.

#include "fboss/agent/hw/sai/diag/DiagShell.h" // @manual=//fboss/agent/hw/sai/diag:diag_shell-fake
#include "fboss/agent/FbossError.h"
#include "fboss/agent/hw/sai/diag/SaiRepl.h" // @manual=//fboss/agent/hw/sai/diag:sai_repl-fake

#include <folly/Exception.h>
#include <folly/File.h>
#include <folly/FileUtil.h>
#include <folly/ScopeGuard.h>
#include <gflags/gflags.h>
#include <gtest/gtest.h>

#include <poll.h>
#include <sys/ioctl.h>
#include <unistd.h>
#include <atomic>
#include <condition_variable>
#include <cstdio>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <utility>

DECLARE_bool(sai_log_to_scribe);
DECLARE_int32(diag_shell_read_timeout_ms);

namespace facebook::fboss {
namespace {

class InputRepl : public Repl {
 public:
  explicit InputRepl(int fd, std::string startupPrompt = {})
      : fd_(fd), startupPrompt_(std::move(startupPrompt)) {}
  std::string getPrompt() const override {
    return "test>";
  }
  std::string getStartupPrompt() const override {
    return startupPrompt_;
  }
  std::vector<folly::File> getStreams() const override {
    std::vector<folly::File> streams;
    streams.emplace_back(fd_, false);
    return streams;
  }

 private:
  void doRun() override {}
  int fd_;
  std::string startupPrompt_;
};

class InputDiagShell : public DiagShell {
 public:
  explicit InputDiagShell(std::string startupPrompt = {})
      : DiagShell(nullptr),
        input_("/dev/null", O_RDWR),
        startupPrompt_(std::move(startupPrompt)) {}
  int inputFd() const {
    return input_.fd();
  }

 protected:
  std::unique_ptr<Repl> makeRepl() const override {
    return std::make_unique<InputRepl>(input_.fd(), startupPrompt_);
  }

 private:
  folly::File input_;
  std::string startupPrompt_;
};

struct SdkState {
  std::mutex mutex;
  std::condition_variable start;
  bool allowStartup{true};
  bool allowPromptTail{true};
  bool splitPrompt{false};
  bool stopped{false};
  std::atomic<int> inputFd{-1};
  std::atomic<int> starts{0};
  std::atomic<int> commands{0};
  std::atomic<long> unreadAfterStartup{-1};
  std::string startupPrefix;
};

class SdkRepl : public Repl {
 public:
  SdkRepl(int input, int output, std::shared_ptr<SdkState> state)
      : input_(input), output_(output), state_(std::move(state)) {
    int fds[2];
    folly::checkUnixError(::pipe(fds), "pipe");
    stopRead_ = folly::File(fds[0], true);
    stopWrite_ = folly::File(fds[1], true);
  }
  ~SdkRepl() noexcept override {
    {
      std::lock_guard lock(state_->mutex);
      state_->stopped = true;
    }
    state_->start.notify_all();
    const char stop = 'x';
    (void)::write(stopWrite_.fd(), &stop, 1);
    if (worker_.joinable()) {
      worker_.join();
    }
  }
  std::string getPrompt() const override {
    return "drivshell>";
  }
  std::string getStartupPrompt() const override {
    return "drivshell>";
  }
  std::vector<folly::File> getStreams() const override {
    std::vector<folly::File> streams;
    streams.emplace_back(input_, false);
    streams.emplace_back(output_, false);
    return streams;
  }

 private:
  void doRun() override {
    // Pin private PTY descriptors, never the test process's standard streams.
    inputCopy_ = folly::File(::dup(input_), true);
    outputCopy_ = folly::File(::dup(output_), true);
    folly::checkUnixError(
        ::fcntl(outputCopy_.fd(), F_SETFL, O_NONBLOCK), "nonblocking PTY");
    state_->inputFd = inputCopy_.fd();
    ++state_->starts;
    worker_ = std::thread([this]() { serve(); });
  }
  bool readable() const {
    pollfd fds[2]{};
    fds[0].fd = inputCopy_.fd();
    fds[0].events = POLLIN;
    fds[1].fd = stopRead_.fd();
    fds[1].events = POLLIN;
    return ::poll(fds, 2, -1) > 0 && !(fds[1].revents & POLLIN) &&
        (fds[0].revents & POLLIN);
  }
  bool writePromptPart(const std::string& text) const {
    size_t offset = 0;
    while (offset < text.size()) {
      pollfd fds[2]{};
      fds[0].fd = outputCopy_.fd();
      fds[0].events = POLLOUT;
      fds[1].fd = stopRead_.fd();
      fds[1].events = POLLIN;
      if (::poll(fds, 2, 1000) <= 0 || (fds[1].revents & POLLIN)) {
        return false;
      }
      const auto count =
          ::write(outputCopy_.fd(), text.data() + offset, text.size() - offset);
      if (count > 0) {
        offset += count;
      } else if (errno != EAGAIN && errno != EINTR) {
        return false;
      }
    }
    return true;
  }
  bool writePrompt() {
    if (!state_->splitPrompt) {
      return writePromptPart(state_->startupPrefix + "drivshell>");
    }
    if (!writePromptPart("driv")) {
      return false;
    }
    std::unique_lock lock(state_->mutex);
    state_->start.wait(
        lock, [this]() { return state_->allowPromptTail || state_->stopped; });
    if (state_->stopped) {
      return false;
    }
    lock.unlock();
    return writePromptPart("shell>");
  }
  void serve() {
    std::unique_lock lock(state_->mutex);
    state_->start.wait(
        lock, [this]() { return state_->allowStartup || state_->stopped; });
    if (state_->stopped) {
      return;
    }
    lock.unlock();
    char inputBuffer[4096];
    char outputBuffer[4096];
    folly::File inputFd(::dup(inputCopy_.fd()), true);
    folly::File outputFd(::dup(outputCopy_.fd()), true);
    std::unique_ptr<FILE, decltype(&std::fclose)> input{
        ::fdopen(inputFd.fd(), "r"), &std::fclose};
    if (!input) {
      return;
    }
    (void)inputFd.release();
    std::unique_ptr<FILE, decltype(&std::fclose)> output{
        ::fdopen(outputFd.fd(), "w"), &std::fclose};
    if (!output) {
      return;
    }
    (void)outputFd.release();
    if (::setvbuf(input.get(), inputBuffer, _IOFBF, sizeof(inputBuffer)) ||
        ::setvbuf(output.get(), outputBuffer, _IOFBF, sizeof(outputBuffer))) {
      return;
    }
    if (!readable()) {
      return;
    }
    // The programmatic protocol always starts with one LF.
    if (std::fgetc(input.get()) != '\n') {
      return;
    }
#if defined(__GLIBC__)
    state_->unreadAfterStartup = input->_IO_read_end - input->_IO_read_ptr;
#endif
    if (!writePrompt()) {
      return;
    }
    std::string command;
    while (readable()) {
      char byte;
      if (::read(inputCopy_.fd(), &byte, 1) != 1) {
        return;
      }
      if (byte != '\n') {
        command += byte;
        continue;
      }
      if (command.rfind("cint ", 0) == 0) {
        ++state_->commands;
        std::fputs("CSIG_SETUP_RV=0\n", output.get());
        // Model the SDK-SAL printer's flush, not global stdout unbuffering.
        std::fflush(output.get());
      } else if (!command.empty()) {
        std::fprintf(output.get(), "Unknown command: %s\n", command.c_str());
        std::fflush(output.get());
      }
      // No prompt on later blank lines: reconnect must not repeat the gate.
      command.clear();
    }
  }
  int input_;
  int output_;
  std::shared_ptr<SdkState> state_;
  folly::File inputCopy_;
  folly::File outputCopy_;
  folly::File stopRead_;
  folly::File stopWrite_;
  std::thread worker_;
};

class SdkDiagShell : public DiagShell {
 public:
  explicit SdkDiagShell(std::shared_ptr<SdkState> state)
      : DiagShell(nullptr),
        state_(std::move(state)),
        input_("/dev/null", O_RDWR),
        output_("/dev/null", O_RDWR) {}

 protected:
  std::unique_ptr<Repl> makeRepl() const override {
    return std::make_unique<SdkRepl>(input_.fd(), output_.fd(), state_);
  }

 private:
  std::shared_ptr<SdkState> state_;
  folly::File input_;
  folly::File output_;
};

class DiagStartupTest : public ::testing::Test {
 protected:
  void SetUp() override {
    FLAGS_sai_log_to_scribe = false;
    FLAGS_diag_shell_read_timeout_ms = 500;
  }
  std::string run(DiagCmdServer& server) {
    return server.diagCmd(
        std::make_unique<fbstring>("cint /tmp/setup.cint\n"),
        std::make_unique<ClientInformation>());
  }
  std::string readInput(int fd) {
    const auto deadline =
        std::chrono::steady_clock::now() + std::chrono::seconds(1);
    std::string input;
    while (std::chrono::steady_clock::now() < deadline) {
      pollfd ready{fd, POLLIN, 0};
      if (::poll(&ready, 1, 100) != 1 || !(ready.revents & POLLIN)) {
        break;
      }
      char bytes[128];
      const auto count = ::read(fd, bytes, sizeof(bytes));
      if (count <= 0) {
        break;
      }
      input.append(bytes, count);
    }
    return input;
  }
  gflags::FlagSaver flags_;
};

TEST_F(DiagStartupTest, SaiReplDeclaresTheNativeStartupMarker) {
  SaiRepl repl(SwitchSaiId(0));
  EXPECT_EQ(repl.getStartupPrompt(), "drivshell>");
  EXPECT_EQ(repl.getPrompt(), ">>> ");
}

TEST_F(DiagStartupTest, StartupPromptMatchesOnlyActualByteOrder) {
  InputDiagShell shell("drivshell>");
  ASSERT_TRUE(shell.tryConnect());
  SCOPE_EXIT {
    shell.disconnect();
  };
  const auto deliver = [&](const std::string& bytes) {
    const auto count =
        folly::writeFull(shell.inputFd(), bytes.data(), bytes.size());
    EXPECT_EQ(count, bytes.size());
    EXPECT_EQ(shell.readOutput(100), bytes);
  };
  // Re-appending cumulative output would manufacture a marker at this seam.
  deliver(">startup text drivshell");
  EXPECT_FALSE(shell.hasSeenStartupPrompt());
  deliver(" unrelated output");
  EXPECT_FALSE(shell.hasSeenStartupPrompt());
  deliver("driv");
  EXPECT_FALSE(shell.hasSeenStartupPrompt());
  deliver("shell>");
  EXPECT_TRUE(shell.hasSeenStartupPrompt());
}

TEST_F(DiagStartupTest, WritesOnlyCommandBytes) {
  InputDiagShell shell;
  ASSERT_TRUE(shell.tryConnect());
  SCOPE_EXIT {
    shell.disconnect();
  };
  const std::string expected = "cint /tmp/setup.cint\n";
  shell.consumeInput(std::make_unique<std::string>(expected), nullptr);
  EXPECT_EQ(readInput(shell.inputFd()), expected);
}

TEST_F(DiagStartupTest, WritesLongCommandBytes) {
  InputDiagShell shell;
  ASSERT_TRUE(shell.tryConnect());
  SCOPE_EXIT {
    shell.disconnect();
  };
  const std::string expected = std::string(400, 'x') + "\n";
  shell.consumeInput(std::make_unique<std::string>(expected), nullptr);
  EXPECT_EQ(readInput(shell.inputFd()), expected);
}

TEST_F(DiagStartupTest, StartupTimeoutDoesNotQueueTheCommand) {
  auto state = std::make_shared<SdkState>();
  state->allowStartup = false;
  SdkDiagShell shell(state);
  DiagCmdServer server(HwAsic::AsicVendor::ASIC_VENDOR_BCM, &shell);
  FLAGS_diag_shell_read_timeout_ms = 50;
  EXPECT_THROW(run(server), FbossError);
  int available = -1;
  ASSERT_EQ(::ioctl(state->inputFd.load(), FIONREAD, &available), 0);
  EXPECT_EQ(available, 1);
  EXPECT_TRUE(shell.tryConnect());
  shell.disconnect();
}

TEST_F(DiagStartupTest, RetryAfterStartupTimeoutStillWaitsForReadiness) {
  auto state = std::make_shared<SdkState>();
  state->allowStartup = false;
  SdkDiagShell shell(state);
  DiagCmdServer server(HwAsic::AsicVendor::ASIC_VENDOR_BCM, &shell);
  FLAGS_diag_shell_read_timeout_ms = 50;
  EXPECT_THROW(run(server), FbossError);
  {
    std::lock_guard lock(state->mutex);
    state->allowStartup = true;
  }
  state->start.notify_all();
  FLAGS_diag_shell_read_timeout_ms = 500;
  EXPECT_NE(run(server).find("CSIG_SETUP_RV=0"), std::string::npos);
  EXPECT_EQ(state->commands, 1);
}

TEST_F(DiagStartupTest, BufferedStartupAndReconnectPreserveCommands) {
  auto state = std::make_shared<SdkState>();
  SdkDiagShell shell(state);
  DiagCmdServer server(HwAsic::AsicVendor::ASIC_VENDOR_BCM, &shell);
  EXPECT_NE(run(server).find("CSIG_SETUP_RV=0"), std::string::npos);
  EXPECT_NE(run(server).find("CSIG_SETUP_RV=0"), std::string::npos);
  EXPECT_EQ(state->starts, 1);
  EXPECT_EQ(state->commands, 2);
#if defined(__GLIBC__)
  EXPECT_EQ(state->unreadAfterStartup, 0);
#endif
}

TEST_F(DiagStartupTest, AcceptsPromptAfterLargeStartupOutput) {
  auto state = std::make_shared<SdkState>();
  state->startupPrefix = std::string(8192, 'x');
  SdkDiagShell shell(state);
  DiagCmdServer server(HwAsic::AsicVendor::ASIC_VENDOR_BCM, &shell);
  EXPECT_NE(run(server).find("CSIG_SETUP_RV=0"), std::string::npos);
}

TEST_F(DiagStartupTest, StreamingReaderAcknowledgesStartupBeforeCommands) {
  auto state = std::make_shared<SdkState>();
  SdkDiagShell shell(state);
  ASSERT_TRUE(shell.tryConnect());
  shell.consumeInput(std::make_unique<std::string>("\n"), nullptr);
  EXPECT_NE(shell.readOutput(500).find("drivshell>"), std::string::npos);
  shell.disconnect();
  DiagCmdServer server(HwAsic::AsicVendor::ASIC_VENDOR_BCM, &shell);
  EXPECT_NE(run(server).find("CSIG_SETUP_RV=0"), std::string::npos);
  EXPECT_EQ(state->starts, 1);
}

TEST_F(DiagStartupTest, PartialStartupPromptSurvivesTimeoutAndReconnect) {
  auto state = std::make_shared<SdkState>();
  state->splitPrompt = true;
  state->allowPromptTail = false;
  SdkDiagShell shell(state);
  DiagCmdServer server(HwAsic::AsicVendor::ASIC_VENDOR_BCM, &shell);
  FLAGS_diag_shell_read_timeout_ms = 50;
  EXPECT_THROW(run(server), FbossError);
  {
    std::lock_guard lock(state->mutex);
    state->allowPromptTail = true;
  }
  state->start.notify_all();
  FLAGS_diag_shell_read_timeout_ms = 500;
  EXPECT_NE(run(server).find("CSIG_SETUP_RV=0"), std::string::npos);
  EXPECT_EQ(state->commands, 1);
}

TEST_F(DiagStartupTest, PythonShellDoesNotWaitForBroadcomPrompt) {
  InputDiagShell shell;
  DiagCmdServer server(HwAsic::AsicVendor::ASIC_VENDOR_TAJO, &shell);
  FLAGS_diag_shell_read_timeout_ms = 20;
  EXPECT_EQ(run(server), "");
}

TEST_F(DiagStartupTest, UnsupportedDialectFailureReleasesConnection) {
  InputDiagShell shell;
  DiagCmdServer server(HwAsic::AsicVendor::ASIC_VENDOR_FAKE, &shell);
  EXPECT_THROW(run(server), FbossError);
  EXPECT_TRUE(shell.tryConnect());
  shell.disconnect();
}

} // namespace
} // namespace facebook::fboss
