#pragma once

// DataRoot's questions as the OS's own boxes and folder picker (the engine's
// MessageDialog and FileDialogs). Usable before any window exists; the
// picker's answer is waited for here, pumping SDL's events (Linux's portal
// answers through them).

#include <optional>
#include <string>

#include "storage/data_root.h"

namespace skynet::storage {

class SystemDataDialogs : public DataDialogs {
public:
    /// `title`: the boxes' and the picker's title ("SkyNET", "SkyNetEdit").
    explicit SystemDataDialogs(std::string title);

    DataReply ask(const std::string& text) override;
    std::optional<std::string> pick(const std::optional<std::string>& start) override;

private:
    std::string title_;
};

}  // namespace skynet::storage
