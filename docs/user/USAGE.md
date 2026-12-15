# Usage

Extract the latest [SDK](https://github.com/boykopovar/AnyDevKit/releases/latest). Add its `bin` directory to `PATH`. Install CMake 3.22+, Ninja, LLD and Clang 18+ or GCC 14+.

`adk setup` downloads [AnyPS5 v0.1.6](https://github.com/boykopovar/AnyPS5/releases/tag/v0.1.6) and [C++ runtime v0.2.0](https://github.com/boykopovar/llvm-cxx-ps/releases/tag/v0.2.0) and prepares C headers and import libraries. To use cached archives, pass `--cache <directory>`. Builds with `ANYDEVKIT_NATIVE_SETUP=OFF` require Python 3.11+ and use `tools/setup.py`.

```sh
adk setup .adk
adk init MyApp --deps .adk
cd MyApp
```

Without `--target`, setup prepares all three platforms. The destination must not exist.

Edit `src/Main.cpp` and `app0/sce_sys/param.json`.

## Build

Replace `<target>` with `windows`, `linux` or `ps5`. Clang is used by default.

```sh
cmake --preset <target>
cmake --build --preset <target>
```

For GCC, use `adk setup .adk --compiler gcc` and configure with `cmake --preset <target> -DADK_COMPILER=gcc`.

Desktop executable: `dist/windows/MyApp.exe` or `dist/linux/MyApp`.

Only imported runtime libraries and their dependencies are copied to `libs`. Declare modules loaded by name with `adk_runtime_libraries(MyApp libName)` in `CMakeLists.txt`.

## Package for PS5

| Format | Command | Output |
| --- | --- | --- |
| FFPFSC (default) | `adk package --target ps5 --format ffpfsc` | `dist/ps5/MyApp.ffpfsc` |
| Debug PKG | `adk package --target ps5 --format pkg` | `dist/ps5/MyApp.pkg` |

An absent `app0/sce_sys/icon0.png` is generated. `pic0.png` and `pic1.png` are optional (3840x2160). An absent `pic1.png` uses `pic0.png`.

## Complete example

`adk init` creates a project from the [BouncingTitle](../../core/PublicSdk/templates/BouncingTitle) template, which renders the project name on the GPU and animates it bouncing across the screen.

```bat
adk setup .adk
adk init MyApp --deps .adk
cd MyApp

cmake --preset windows
cmake --build --preset windows
dist\windows\MyApp.exe

cmake --preset ps5
cmake --build --preset ps5
adk package --target ps5
```

PS5 image: `dist/ps5/MyApp.ffpfsc`.

## Standalone ELF

```sh
adk init MyTool --kind elf --deps .adk
cd MyTool
cmake --preset <target>
cmake --build --preset <target>
```

Use `windows`, `linux` or `ps5` as `<target>`. The PS5 output is `dist/ps5/MyTool.elf` for an ELF Loader. It uses freestanding C++20 without PRX imports, C++ runtime, global constructors or TLS; `adk package` does not apply. Desktop outputs use the ADK runtime: `dist/windows/MyTool.exe` and `dist/linux/MyTool`.

