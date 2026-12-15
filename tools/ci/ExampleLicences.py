from pathlib import Path


def files(sdk: Path, dependencies: Path, target: str):
    entries = (
        (sdk / "licences/AnyDevKit/LICENSE", "AnyDevKit/LICENSE"),
        (sdk / "licences/AnyPS5/LICENSE", "AnyPS5/LICENSE"),
        (sdk / "licences/AnyPS5/Winpthreads-COPYING.txt", "AnyPS5/Winpthreads-COPYING.txt"),
        (sdk / "licences/AnyPS5/Unicode-LICENSE.txt", "AnyPS5/Unicode-LICENSE.txt"),
        (sdk / "licences/AnyPS5/libxml2-NOTICES.txt", "AnyPS5/libxml2-NOTICES.txt"),
        (dependencies / target / "anycxx/LICENSE.TXT", "llvm-cxx-ps/LICENSE.TXT"),
        (dependencies / target / "anycxx/share/licenses/compiler-rt-LICENSE.TXT", "compiler-rt/LICENSE.TXT"),
    )
    for source, _ in entries:
        if not source.is_file():
            raise FileNotFoundError(source)
    return entries
