#include "Commands/NidCommand.hpp"
#include "IO/Files.hpp"
#include "WindowsStartupBuilder.hpp"
#include <nid/BinaryPatcherFactory.hpp>
#include <nid/ExportExclusions.hpp>
#include <cstring>
#include <filesystem>
#include <stdexcept>

namespace AnyDevKit::PublicSdk {

void NidCommand::Run(std::string_view command, Arguments& arguments) {
    if (command != "nid" && command != "exports") throw std::invalid_argument("Unsupported NidCommand command");
    const auto input = arguments.Require("input");
    const auto output = arguments.Require("output");
    Files::RequireNew(Files::Path(output));
    if (command == "exports") {
        arguments.Finish();
        if (!Nid::WriteExportList(input, output)) throw std::runtime_error("Cannot write export list");
        return;
    }

    Nid::PatchOptions options;
    options.executable = arguments.Flag("exec");
    options.onlySce = arguments.Flag("only-sce");
    const bool windowsStartup = arguments.Flag("windows-startup");
    if (windowsStartup && !options.executable) throw std::invalid_argument("--windows-startup requires --exec");
    if (options.onlySce && !options.executable) throw std::invalid_argument("--only-sce requires --exec");
    const auto library = options.executable ? arguments.Optional("library") : arguments.Require("library");
    std::unordered_set<std::string> excluded;

    for (const auto& path : arguments.Many("preserve-exports")) {
        const auto names = Nid::ReadExportExclusions(path);
        excluded.insert(names.begin(), names.end());
    }

    for (const auto& path : arguments.Many("preserve-export-list")) {
        const auto names = Nid::ReadExportList(path);
        excluded.insert(names.begin(), names.end());
    }

    arguments.Finish();
    const auto inputPath = Files::Path(input);
    const auto outputPath = Files::Path(output);
    const auto source = Files::Read(inputPath);
    const auto permissions = std::filesystem::status(inputPath).permissions();
    std::vector<std::uint8_t> bytes(source.size());
    if (!bytes.empty()) std::memcpy(bytes.data(), source.data(), source.size());
    if (windowsStartup) WindowsStartupBuilder::PrepareExecutable(std::as_writable_bytes(std::span(bytes)));
    const auto patcher = Nid::MakePatcher(bytes);
    if (!patcher) throw std::invalid_argument("Unsupported binary format");
    patcher->PatchNids(bytes, library, excluded, options);
    Files::Write(outputPath, std::as_bytes(std::span(bytes)));
    std::filesystem::permissions(outputPath, permissions, std::filesystem::perm_options::replace);
}

}

