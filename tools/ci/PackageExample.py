import argparse
from pathlib import Path
import re
import shutil
import tarfile
import zipfile

from ExampleLicences import files as licence_files

parser = argparse.ArgumentParser()
parser.add_argument("--project", type=Path, required=True)
parser.add_argument("--sdk", type=Path, required=True)
parser.add_argument("--deps", type=Path, required=True)
parser.add_argument("--directory", type=Path, required=True)
parser.add_argument("--target", choices=["windows", "linux", "ps5"], required=True)
parser.add_argument("--example", choices=["Calculator3D", "CppStandardLibrary"], required=True)
parser.add_argument("--version", required=True)
options = parser.parse_args()
if not re.fullmatch(r"[A-Za-z0-9][A-Za-z0-9._-]*", options.version):
    raise ValueError("Invalid release version")
options.directory.mkdir(parents=True, exist_ok=False)
name = f"{options.example}-{options.version}-{options.target}-x86_64"
source = options.project / "dist" / options.target
if options.target == "ps5":
    for _, destination in licence_files(options.sdk, options.deps, options.target):
        if not (options.project / "app0/licences" / destination).is_file():
            raise RuntimeError("Missing PS5 example license: " + destination)
    package = options.directory / (name + ".ffpfsc")
    shutil.copy2(source / (options.example + ".ffpfsc"), package)
else:
    suffix = ".exe" if options.target == "windows" else ""
    if not (source / (options.example + suffix)).is_file():
        raise RuntimeError("Missing desktop executable")
    if not (source / "libs/libc.prx").is_file():
        raise RuntimeError("Missing desktop runtime")
    parameter = source / "app0/sce_sys/param.json"
    if not parameter.is_file():
        raise RuntimeError("Missing application metadata")
    extras = [(source, "licences/" + destination) for source, destination in licence_files(options.sdk, options.deps, options.target)]
    if options.target == "windows":
        package = options.directory / (name + ".zip")
        with zipfile.ZipFile(package, "x", compression=zipfile.ZIP_DEFLATED) as archive:
            for path in sorted(source.rglob("*")):
                if path.is_file():
                    archive.write(path, path.relative_to(source).as_posix())
            for path, destination in extras:
                archive.write(path, destination)
    else:
        package = options.directory / (name + ".tar.gz")
        def permissions(entry):
            if entry.name == options.example:
                entry.mode = 0o755
            return entry

        with tarfile.open(package, "x:gz") as archive:
            for path in sorted(source.iterdir()):
                archive.add(path, arcname=path.name, filter=permissions)
            for path, destination in extras:
                archive.add(path, arcname=destination)
if package.stat().st_size == 0:
    raise RuntimeError("Empty example package")
print(package)

