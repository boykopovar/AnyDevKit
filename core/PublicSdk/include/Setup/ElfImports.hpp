#ifndef ANYDEVKIT_PUBLICSDK_SETUP_ELFIMPORTS_HPP
#define ANYDEVKIT_PUBLICSDK_SETUP_ELFIMPORTS_HPP

#include <filesystem>

namespace AnyDevKit::PublicSdk {

class ElfImports final {
public:
    static void Prepare(const std::filesystem::path& source, const std::filesystem::path& destination);
};

}

#endif
