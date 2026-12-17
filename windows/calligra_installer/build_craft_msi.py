"""Build an x64 MSI from a self-contained Craft runtime using WiX 3."""

import argparse
import hashlib
from pathlib import Path
import subprocess
import xml.etree.ElementTree as ET


WIX_NS = "http://schemas.microsoft.com/wix/2006/wi"
SHORTCUTS = {
    "bin/calligrawords.exe": "Calligra Words",
    "bin/calligrastage.exe": "Calligra Stage",
    "bin/calligrasheets.exe": "Calligra Sheets",
    "bin/karbon.exe": "Karbon",
}


def element(parent, tag, **attributes):
    return ET.SubElement(parent, f"{{{WIX_NS}}}{tag}", attributes)


def identifier(prefix, relative):
    digest = hashlib.sha256(relative.as_posix().lower().encode("utf-8")).hexdigest()
    return f"{prefix}_{digest[:32]}"


def add_payload(runtime, install_dir, feature, shortcuts):
    directories = {Path("."): install_dir}
    files = sorted(path for path in runtime.rglob("*") if path.is_file())
    for path in files:
        relative = path.relative_to(runtime)
        path_key = relative.as_posix()
        if path_key == "bin/calligralauncher.exe" and path_key not in shortcuts:
            continue
        for parent in reversed(relative.parents):
            if parent not in directories:
                directories[parent] = element(
                    directories[parent.parent], "Directory",
                    Id=identifier("dir", parent), Name=parent.name,
                )
        component_id = identifier("cmp", relative)
        component = element(
            directories[relative.parent], "Component",
            Id=component_id, Guid="*", Win64="yes",
        )
        file = element(
            component, "File", Id=identifier("file", relative),
            Source=str(path), KeyPath="yes",
        )
        name = shortcuts.get(path_key)
        if name:
            element(
                file, "Shortcut", Id=identifier("link", relative),
                Name=name, Directory="ProgramMenuFolder", Advertise="yes",
                WorkingDirectory=identifier("dir", Path("bin")),
            )
        element(feature, "ComponentRef", Id=component_id)


def build(runtime, wix_dir, version, output):
    required = [*SHORTCUTS, "bin/Qt6Core.dll", "bin/qt.conf",
                "bin/plugins/platforms/qwindows.dll"]
    missing = [name for name in required if not (runtime / name).is_file()]
    if missing:
        raise SystemExit("Missing runtime files: " + ", ".join(missing))
    parts = version.split(".")
    if (len(parts) != 3 or not all(part.isascii() and part.isdecimal() for part in parts)
            or any(int(part) > limit for part, limit in zip(parts, (255, 255, 65535)))):
        raise SystemExit("Version must be a valid three-part Windows Installer version.")
    version = ".".join(str(int(part)) for part in parts)
    app_shortcuts = dict(SHORTCUTS)
    launcher_files = (
        "bin/calligralauncher.exe",
        "bin/qml/QtQuick/qmldir",
        "bin/qml/org/kde/kirigami/qmldir",
        "bin/qml/org/kde/kirigamiaddons/delegates/qmldir",
        "bin/qml/org/kde/kirigamiaddons/components/qmldir",
    )
    if all((runtime / name).is_file() for name in launcher_files):
        app_shortcuts["bin/calligralauncher.exe"] = "Calligra NG"
    else:
        print("Omitting the Calligra launcher because its QML runtime is incomplete.")

    ET.register_namespace("", WIX_NS)
    root = ET.Element(f"{{{WIX_NS}}}Wix")
    product = element(
        root, "Product", Id="*", Name="Calligra NG", Language="1033",
        Version=version, Manufacturer="Calligra NG",
        UpgradeCode="B341B6D8-2C6F-4DEA-B357-5F5F86962828",
    )
    element(product, "Package", InstallerVersion="500", Compressed="yes",
            InstallScope="perMachine", Platform="x64")
    element(product, "MajorUpgrade",
            DowngradeErrorMessage="A newer version of Calligra NG is already installed.")
    element(product, "MediaTemplate", EmbedCab="yes")
    target = element(product, "Directory", Id="TARGETDIR", Name="SourceDir")
    program_files = element(target, "Directory", Id="ProgramFiles64Folder")
    install_dir = element(program_files, "Directory", Id="INSTALLFOLDER", Name="Calligra NG")
    element(target, "Directory", Id="ProgramMenuFolder")
    feature = element(product, "Feature", Id="CalligraNG", Title="Calligra NG", Level="1")
    add_payload(runtime, install_dir, feature, app_shortcuts)

    output.parent.mkdir(parents=True, exist_ok=True)
    source = output.with_suffix(".wxs")
    obj = output.with_suffix(".wixobj")
    ET.indent(root)
    ET.ElementTree(root).write(source, encoding="utf-8", xml_declaration=True)
    subprocess.run([wix_dir / "candle.exe", "-nologo", "-arch", "x64",
                    "-out", obj, source], check=True)
    subprocess.run([wix_dir / "light.exe", "-nologo", "-out", output, obj], check=True)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("runtime", type=Path, help="Craft package staging directory")
    parser.add_argument("wix_dir", type=Path, help="Directory containing candle.exe and light.exe")
    parser.add_argument("version", help="Three-part product version")
    parser.add_argument("output", type=Path, help="Output MSI path")
    args = parser.parse_args()
    build(args.runtime.resolve(), args.wix_dir.resolve(), args.version, args.output.resolve())
