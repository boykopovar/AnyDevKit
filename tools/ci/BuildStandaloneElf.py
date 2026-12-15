import argparse
from pathlib import Path
import subprocess
import sys

parser = argparse.ArgumentParser()
parser.add_argument("--sdk", type=Path, required=True)
parser.add_argument("--deps", type=Path, required=True)
parser.add_argument("--directory", type=Path, required=True)
parser.add_argument("--target", choices=["windows", "linux", "ps5"], required=True)
options = parser.parse_args()
sdk = options.sdk.resolve(strict=True)
dependencies = options.deps.resolve(strict=True)
project = options.directory.resolve()
adk = sdk / "bin" / ("adk.exe" if sys.platform == "win32" else "adk")
subprocess.run([adk, "init", "ElfSmoke", "--kind", "elf", "--deps", dependencies, "--directory", project], check=True)
if (project / "app0").exists() or (project / "adk.json").exists():
    raise RuntimeError("Standalone ELF project contains application metadata")


def run(name, command):
    print(" ".join(map(str, command)), flush=True)
    logs = project / "logs"
    logs.mkdir(exist_ok=True)
    with (logs / (name + ".log")).open("w", encoding="utf-8") as log:
        result = subprocess.run(list(map(str, command)), cwd=project, stdout=log, stderr=subprocess.STDOUT)
    if result.returncode:
        print((logs / (name + ".log")).read_text(encoding="utf-8", errors="replace"), flush=True)
        raise RuntimeError(f"{name} failed: {result.returncode}")


run("configure", ["cmake", "--preset", options.target, "-DCMAKE_EXPORT_COMPILE_COMMANDS=ON"])
run("build", ["cmake", "--build", "--preset", options.target, "--parallel", "4"])
output = project / "dist" / options.target / ("ElfSmoke.exe" if options.target == "windows" else "ElfSmoke.elf" if options.target == "ps5" else "ElfSmoke")
if not output.is_file() or output.stat().st_size == 0:
    raise RuntimeError(f"Missing standalone ELF output: {output}")
if options.target == "ps5":
    run("layout", [sys.executable, Path(__file__).with_name("VerifyElfLoader.py"), output])
else:
    run("runtime", [output])
print(f"Built and checked {output}", flush=True)
