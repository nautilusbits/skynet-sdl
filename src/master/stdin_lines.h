#pragma once

// The console's lines, read by a background thread so the master's loop never
// blocks on stdin. Raw OS reads (ReadFile / read), not the C runtime's stdio:
// a thread parked in fgets holds stdin's lock, which exit() would wait on.
// The thread is detached; it ends with stdin or with the process.

#include <memory>
#include <string>
#include <vector>

namespace skynet::master {

class StdinLines {
public:
    StdinLines();

    /// The lines typed since the last call, oldest first.
    std::vector<std::string> take();

private:
    struct Shared;
    std::shared_ptr<Shared> shared_;
};

}  // namespace skynet::master
