#include "Setup/Installer.hpp"
#include "Setup/Archives.hpp"
#include "Setup/Downloads.hpp"
#include "Setup/ElfImports.hpp"
#include <algorithm>
#include <array>
#include <charconv>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <nlohmann/json.hpp>
#include <optional>
#include <random>
#include <regex>
#include <set>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <tuple>
#include <vector>

namespace AnyDevKit::PublicSdk {

namespace {

struct Options {
    std::filesystem::path Root;
    std::filesystem::path Cache;
    std::vector<std::string> Targets;
    std::string AnyPs5 = "v0.1.6";
    std::string AnyCxx = "v0.2.0";
    std::string Compiler = "clang";
};

struct Scratch {
    std::filesystem::path Path;
    ~Scratch() {
        std::error_code error;
        std::filesystem::remove_all(Path, error);
    }
};

std::filesystem::path newScratch(const std::filesystem::path& parent) {
    std::random_device random;
    for (unsigned attempt = 0; attempt < 32; ++attempt) {
        const auto candidate = parent / ("adk-setup-" + std::to_string(random()) + "-" + std::to_string(random()));
        if (std::filesystem::create_directory(candidate)) return candidate;
    }
    throw std::runtime_error("Cannot create setup workspace");
}

Options parse(std::span<const std::string> arguments) {
    if (arguments.empty() || arguments.front().empty() || arguments.front().starts_with("--")) throw std::invalid_argument("Expected adk setup directory");
    Options result;
    result.Root = std::filesystem::absolute(arguments.front()).lexically_normal();
    bool cacheSeen = false;
    bool ps5Seen = false;
    bool cxxSeen = false;
    bool compilerSeen = false;
    for (std::size_t i = 1; i < arguments.size(); i += 2) {
        if (i + 1 == arguments.size() || !arguments[i].starts_with("--") || arguments[i + 1].starts_with("--")) throw std::invalid_argument("Expected --option value for adk setup");
        const auto& option = arguments[i];
        const auto& value = arguments[i + 1];
        if (value.empty()) throw std::invalid_argument("Empty setup option value");
        if (option == "--target") {
            if (value != "windows" && value != "linux" && value != "ps5") throw std::invalid_argument("Invalid setup target: " + value);
            if (std::find(result.Targets.begin(), result.Targets.end(), value) == result.Targets.end()) result.Targets.push_back(value);
        } else if (option == "--cache") {
            if (cacheSeen) throw std::invalid_argument("Duplicate --cache");
            result.Cache = std::filesystem::absolute(value).lexically_normal();
            cacheSeen = true;
        } else if (option == "--anyps5-version") {
            if (ps5Seen) throw std::invalid_argument("Duplicate --anyps5-version");
            result.AnyPs5 = value;
            ps5Seen = true;
        } else if (option == "--anycxx-version") {
            if (cxxSeen) throw std::invalid_argument("Duplicate --anycxx-version");
            result.AnyCxx = value;
            cxxSeen = true;
        } else if (option == "--compiler") {
            if (compilerSeen || (value != "clang" && value != "gcc")) throw std::invalid_argument("Invalid --compiler");
            result.Compiler = value;
            compilerSeen = true;
        } else throw std::invalid_argument("Unknown setup option: " + option);
    }
    if (result.Targets.empty()) result.Targets = {"windows", "linux", "ps5"};
    if (result.Cache.empty()) result.Cache = result.Root.parent_path() / ".adk-downloads";
    return result;
}

std::string tag(const nlohmann::json& release) {
    return release.at("tag_name").get<std::string>();
}

std::string cxxVersion(const nlohmann::json& release) {
    const auto value = tag(release);
    if (value.empty() || value.front() != 'v') throw std::runtime_error("Invalid C++ runtime release tag");
    std::array<unsigned, 3> components{};
    std::string_view remaining(value);
    remaining.remove_prefix(1);
    for (std::size_t i = 0; i < components.size(); ++i) {
        const auto separator = remaining.find('.');
        if ((separator == std::string_view::npos) != (i == components.size() - 1)) throw std::runtime_error("Invalid C++ runtime release tag");
        const auto part = remaining.substr(0, separator);
        if (part.empty() || (part.size() > 1 && part.front() == '0')) throw std::runtime_error("Invalid C++ runtime release tag");
        const auto parsed = std::from_chars(part.data(), part.data() + part.size(), components[i]);
        if (parsed.ec != std::errc{} || parsed.ptr != part.data() + part.size()) throw std::runtime_error("Invalid C++ runtime release tag");
        if (separator != std::string_view::npos) remaining.remove_prefix(separator + 1);
    }
    if (std::tie(components[0], components[1], components[2]) < std::tuple{0u, 1u, 3u}) throw std::runtime_error("llvm-cxx-ps v0.1.3 or newer is required");
    return value.substr(1);
}

std::filesystem::path unpack(const nlohmann::json& release, const std::string& name, const std::filesystem::path& cache, const std::filesystem::path& destination) {
    const auto path = Downloads::Download(Downloads::Asset(release, name), cache);
    Archives::Extract(path, destination);
    return destination;
}

void windowsHeaders(const std::filesystem::path& cache, const std::filesystem::path& destination) {
    const auto release = Downloads::Release("brechtsanders/winlibs_mingw", "15.2.0posix-14.0.0-ucrt-r7");
    const auto archive = Downloads::Download(Downloads::Asset(release, "winlibs-x86_64-posix-seh-gcc-15.2.0-mingw-w64ucrt-14.0.0-r7.zip"), cache);
    constexpr std::string_view prefix = "mingw64/x86_64-w64-mingw32/include/";
    Archives::Extract(archive, destination, [prefix](const std::filesystem::path& path) -> std::optional<std::filesystem::path> {
        const auto value = path.generic_string();
        if (!value.starts_with(prefix)) return std::nullopt;
        return std::filesystem::path("include") / value.substr(prefix.size());
    });
    if (!std::filesystem::is_regular_file(destination / "include/stdlib.h")) throw std::runtime_error("Windows sysroot has no stdlib.h");
}

void elfHeaders(const std::filesystem::path& cache, const std::filesystem::path& destination) {
    const std::array sources{
        DownloadSource{"https://deb.debian.org/debian/pool/main/g/glibc/libc6-dev_2.36-9+deb12u14_amd64.deb", "0218fc2befcd784c1b0c6292c0a137ce89fad054efaa579ad083bee0f2c01aae", std::nullopt},
        DownloadSource{"https://deb.debian.org/debian/pool/main/l/linux/linux-libc-dev_6.1.176-1_amd64.deb", "8bb258735b9dffbb111da778ebdd024750878e435ffd9dfcadcb6762ede6b4cf", std::nullopt}
    };
    Archives::ExtractDebian(Downloads::Download(sources[0], cache), destination);
    const auto kernelArchive = Downloads::Download(sources[1], cache);
    const auto available = Archives::ReadDebianHeaders(kernelArchive);
    const auto installed = destination / "usr/include";
    std::vector<std::string> pending;
    for (const auto& entry : std::filesystem::recursive_directory_iterator(installed)) {
        if (!entry.is_regular_file() || entry.path().extension() != ".h") continue;
        std::ifstream input(entry.path(), std::ios::binary);
        if (!input) throw std::runtime_error("Cannot read C header: " + entry.path().string());
        pending.emplace_back(std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>());
    }
    const std::regex include(R"(#\s*include\s*[<"]([^>"]+))");
    std::set<std::string> selected;
    while (!pending.empty()) {
        auto text = std::move(pending.back());
        pending.pop_back();
        for (std::sregex_iterator match(text.begin(), text.end(), include), end; match != end; ++match) {
            auto name = (*match)[1].str();
            if (name.starts_with("asm/")) name = "x86_64-linux-gnu/" + name;
            if (!selected.insert(name).second) continue;
            const auto source = available.find(name);
            if (source == available.end()) continue;
            const auto output = installed / name;
            std::filesystem::create_directories(output.parent_path());
            if (std::filesystem::exists(output)) throw std::runtime_error("Duplicate C header: " + output.string());
            std::ofstream file(output, std::ios::binary);
            if (!file || !file.write(source->second.data(), static_cast<std::streamsize>(source->second.size()))) throw std::runtime_error("Cannot write C header: " + output.string());
            pending.push_back(source->second);
        }
    }
    Archives::ExtractDebian(kernelArchive, destination, false);
    if (!std::filesystem::is_regular_file(destination / "usr/include/stdlib.h")) throw std::runtime_error("ELF sysroot has no stdlib.h");
}

void packageModuli(const std::filesystem::path& cache, const std::filesystem::path& destination) {
    constexpr std::string_view revision = "2ab6d45f2509dc474c347f7f72fa57b921776e3a";
    const auto base = std::string("https://raw.githubusercontent.com/pearlxcore/ProsperoPkgTool/") + std::string(revision) + "/";
    const std::array sources{
        DownloadSource{base + "LICENSE", "17c3f126cbb4d139a5716a4f02034ff89d5d7993cd1fd043159bbac4dc7c34df", 1068},
        DownloadSource{base + "ProsperoPkgTool/Keys/passcode.bin", "81e8283d582f522d8da34565ecd6ab39a38b3d3c0cacef078df97d2b285ec24e", 2688},
        DownloadSource{base + "ProsperoPkgTool/Keys/mount_image.bin", "4510462812321cea26b4c0155e363955b16e31b89252b92510accad02eca5cd0", 384}
    };
    std::filesystem::create_directory(destination);
    for (const auto& source : sources) {
        const auto file = Downloads::Download(source, cache / "pkg" / revision);
        std::filesystem::copy_file(file, destination / file.filename());
    }
}

void prepare(const std::string& target, const std::filesystem::path& root, const std::filesystem::path& scratch, const std::filesystem::path& cache, const nlohmann::json& anyps5, const nlohmann::json& anycxx, const std::string& compiler) {
    const auto directory = root / target;
    const auto platform = target == "windows" ? "windows" : "linux";
    const auto native = scratch / platform;
    if (!std::filesystem::exists(native)) unpack(anyps5, "prx-" + std::string(platform) + "-unpatched-" + tag(anyps5) + ".zip", cache, native);
    const auto libraries = native / "libs";
    if (!std::filesystem::is_regular_file(libraries / "libc.prx")) throw std::runtime_error("Unpatched release is missing libc.prx");
    const auto imports = directory / "imports";
    std::filesystem::create_directories(imports);
    std::vector<std::filesystem::path> modules;
    for (const auto& entry : std::filesystem::directory_iterator(libraries)) if (entry.is_regular_file() && entry.path().extension() == ".prx") modules.push_back(entry.path());
    std::sort(modules.begin(), modules.end());
    for (const auto& module : modules) {
        const auto name = module.stem().string();
        const auto source = target == "windows" ? libraries / "implib" / ("lib" + name + ".dll.a") : module;
        const auto output = target == "windows" ? imports / (name + ".a") : imports / module.filename();
        if (!std::filesystem::is_regular_file(source)) throw std::runtime_error("Missing release import library: " + source.string());
        if (target == "windows") std::filesystem::copy_file(source, output);
        else ElfImports::Prepare(source, output);
    }
    if (target != "ps5") {
        const auto runtime = scratch / (std::string(platform) + "-runtime");
        unpack(anyps5, "prx-" + std::string(platform) + "-" + tag(anyps5) + ".zip", cache, runtime);
        std::filesystem::rename(runtime / "libs", directory / "runtime");
    }
    const auto suffix = target == "windows" ? ".zip" : ".tar.gz";
    const auto variant = target == "windows" && compiler == "gcc" ? "windows-gcc" : target;
    unpack(anycxx, "llvm-cxx-ps-" + cxxVersion(anycxx) + "-" + variant + "-x86_64" + suffix, cache, directory / "anycxx");
    if (!std::filesystem::is_regular_file(directory / "anycxx/lib/cmake/AnyLibcxx/AnyLibcxxConfig.cmake")) throw std::runtime_error("C++ release is missing its CMake configuration");
    if (target == "windows") windowsHeaders(cache, directory / "sysroot");
    else elfHeaders(cache, directory / "sysroot");
    if (target == "ps5") packageModuli(cache, directory / "pkg");
    std::cout << "Prepared " << target << std::endl;
}

}

void Installer::Run(std::span<const std::string> arguments) {
    const auto options = parse(arguments);
    if (std::filesystem::exists(options.Root)) throw std::runtime_error("Dependency directory already exists: " + options.Root.string());
    std::filesystem::create_directories(options.Root.parent_path());
    const auto anyps5 = Downloads::Release("boykopovar/AnyPS5", options.AnyPs5);
    const auto anycxx = Downloads::Release("boykopovar/llvm-cxx-ps", options.AnyCxx);
    cxxVersion(anycxx);
    std::cout << "Using AnyPS5 " << tag(anyps5) << " and llvm-cxx-ps " << tag(anycxx) << std::endl;
    Scratch scratch{newScratch(options.Root.parent_path())};
    const auto staging = scratch.Path / "dependencies";
    const auto headers = unpack(anyps5, "prx-headers-" + tag(anyps5) + ".zip", options.Cache, scratch.Path / "headers");
    if (!std::filesystem::is_directory(headers / "include") || !std::filesystem::is_regular_file(headers / "LICENSE")) throw std::runtime_error("Invalid AnyPS5 headers archive");
    std::filesystem::create_directory(staging);
    std::filesystem::copy(headers / "include", staging / "include", std::filesystem::copy_options::recursive);
    std::filesystem::copy_file(headers / "LICENSE", staging / "AnyPS5-LICENSE");
    for (const auto& target : options.Targets) prepare(target, staging, scratch.Path, options.Cache, anyps5, anycxx, options.Compiler);
    const nlohmann::json metadata{{"schemaVersion", 1}, {"anyps5", tag(anyps5)}, {"anycxx", tag(anycxx)}, {"targets", options.Targets}, {"compiler", options.Compiler}};
    std::ofstream output(staging / "dependencies.json", std::ios::binary);
    if (!output) throw std::runtime_error("Cannot write setup metadata");
    output << metadata.dump(2) << '\n';
    output.close();
    if (!output) throw std::runtime_error("Cannot write setup metadata");
    std::filesystem::rename(staging, options.Root);
    std::cout << "Dependencies installed: " << options.Root << std::endl;
}

}
