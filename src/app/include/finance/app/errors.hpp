#pragma once

#include <stdexcept>

namespace finance::app {

/// Something the user can fix: invalid input, an unknown name, a rule violation.
/// Front ends show the message as-is.
class UserError : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};

} // namespace finance::app
