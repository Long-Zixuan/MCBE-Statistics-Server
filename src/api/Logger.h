#pragma once

#include <functional>
#include <string>

// Small printf-style logging facade kept from the original LMSS code.
// Messages are forwarded to the LeviLamina mod logger and mirrored to
// <mods>/lmss/data/logs.txt so the old troubleshooting workflow still works.
class Logger {
public:
    using Sink = std::function<void(std::string const&)>;

    static void setSink(Sink sink);
    static void log(const char* format, ...);
};
