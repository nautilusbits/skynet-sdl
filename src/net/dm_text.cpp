#include "net/dm_text.h"

#include <iomanip>
#include <sstream>

namespace skynet::net::dm_text {

std::string num0(double value) {
    std::ostringstream out;
    out << std::fixed << std::setprecision(0) << value;
    return out.str();
}

std::string place(const retroeng::Vec3& at) {
    return num0(at.x) + "," + num0(at.y) + "," + num0(at.z);
}

std::string map_tag(int map) {
    std::ostringstream out;
    out << "MAP." << std::setw(3) << std::setfill('0') << map;
    return out.str();
}

std::string hex5(int value) {
    std::ostringstream out;
    out << "@" << std::setw(5) << std::setfill('0') << std::hex << value;
    return out.str();
}

std::string vehicle_name(missions::VehicleMode mode) {
    return mode == missions::VehicleMode::Jeep ? "Jeep" : "Hk";
}

std::string class_name(DmClass cls) {
    return cls == DmClass::Terminator ? "TERMINATOR" : "HUMAN";
}

void replace_all(std::string& text, std::string_view what,
                 const std::string& with) {
    if (what.empty()) {
        return;
    }
    std::size_t at = 0;
    while ((at = text.find(what, at)) != std::string::npos) {
        text.replace(at, what.size(), with);
        at += with.size();
    }
}

}  // namespace skynet::net::dm_text
