#ifndef ANYDEVKIT_PUBLICSDK_ELFCOMMAND_HPP
#define ANYDEVKIT_PUBLICSDK_ELFCOMMAND_HPP

#include "CommandLine/Arguments.hpp"
#include <string_view>

namespace AnyDevKit::PublicSdk {

class ElfCommand final {
public:
    static void Run(std::string_view command, Arguments& arguments);
};

}

#endif
