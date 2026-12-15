#ifndef ANYDEVKIT_PUBLICSDK_SETUP_INSTALLER_HPP
#define ANYDEVKIT_PUBLICSDK_SETUP_INSTALLER_HPP

#include <span>
#include <string>

namespace AnyDevKit::PublicSdk {

class Installer final {
public:
    static void Run(std::span<const std::string> arguments);
};

}

#endif
