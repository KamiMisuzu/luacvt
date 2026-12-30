#pragma once

#include <stdexcept>
#include <string>
#include <utility>

namespace luacvt {

struct SourceLoc {
    int line = 1;
    int column = 1;
};

class CompileError : public std::runtime_error {
public:
    CompileError(SourceLoc loc, const std::string& message)
        : std::runtime_error(format(loc, message)), loc_(loc) {}

    SourceLoc loc() const { return loc_; }

private:
    static std::string format(SourceLoc loc, const std::string& message) {
        return std::to_string(loc.line) + ":" + std::to_string(loc.column) + ": " + message;
    }

    SourceLoc loc_;
};

}  // namespace luacvt
