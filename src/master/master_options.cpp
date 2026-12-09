#include "master/master_options.h"

#include <cerrno>
#include <cmath>
#include <cstdlib>

namespace skynet::master {

namespace {

constexpr int max_port = 65535;

/// C#'s NumberStyles.None: digits only, no sign or spaces.
bool try_port(const std::string& text, int& out) {
    if (text.empty() || text.size() > 5) {
        return false;
    }

    int value = 0;
    for (const char c : text) {
        if (c < '0' || c > '9') {
            return false;
        }
        value = value * 10 + (c - '0');
    }
    if (value > max_port) {
        return false;
    }
    out = value;
    return true;
}

/// C#'s NumberStyles.Float, invariant: "2", "1.5", "1e3".
bool try_seconds(const std::string& text, double& out) {
    if (text.empty()) {
        return false;
    }

    char* end = nullptr;
    errno = 0;
    const double value = std::strtod(text.c_str(), &end);
    if (end == text.c_str() || *end != '\0' || !std::isfinite(value)) {
        return false;
    }
    out = value;
    return true;
}

}  // namespace

OptionsVerdict MasterOptions::parse(const std::vector<std::string>& args,
                                    MasterOptions& out, std::string& error) {
    for (std::size_t i = 0; i < args.size(); ++i) {
        // "--key=value", else the next argument is the value.
        const std::string& a = args[i];
        const std::size_t eq = a.find('=');
        const bool joined = eq != std::string::npos && eq > 0;
        const std::string key = joined ? a.substr(0, eq) : a;
        const auto value = [&]() -> std::string {
            if (joined) {
                return a.substr(eq + 1);
            }
            return i + 1 < args.size() ? args[++i] : std::string();
        };

        if (key == "--help" || key == "-h" || key == "/?") {
            return OptionsVerdict::Help;
        }
        if (key == "--config") {
            out.config = value();
            continue;
        }
        if (key == "--port") {
            int port = 0;
            if (!try_port(value(), port)) {
                error = "--port takes 0-65535";
                return OptionsVerdict::Bad;
            }
            out.port = port;
            continue;
        }
        if (key == "--bind") {
            retroeng::net::IpAddress bind;
            if (!retroeng::net::IpAddress::try_parse(value(), bind)) {
                error = "--bind takes an IP address";
                return OptionsVerdict::Bad;
            }
            out.bind = bind;
            continue;
        }
        if (key == "--quit-after") {
            double after = 0.0;
            if (!try_seconds(value(), after) || after < 0.0) {
                error = "--quit-after takes seconds";
                return OptionsVerdict::Bad;
            }
            out.quit_after = after;
            continue;
        }

        error = "unknown option " + key +
                " (--config FILE, --port N, --bind IP, --quit-after S)";
        return OptionsVerdict::Bad;
    }
    return OptionsVerdict::Run;
}

}  // namespace skynet::master
