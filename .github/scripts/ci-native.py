"""Native package staging hook for the immutable shared OBS CI engine."""
import json
from pathlib import Path
import plistlib
import shutil
import tempfile
import native_ctest

from native_caller import layout, verify_payload
import native_sdk as sdk

# Read the module identity from the validated manifest.
ROOT = Path(__file__).resolve().parents[2]
MODULE = json.loads((ROOT / "buildspec.json").read_text(encoding="utf-8"))["name"]


def configure(root, work, target, version):
    sdk.sdk_pin(version)
    if target not in ("windows-x64", "macos-arm64", "macos-x86_64"):
        raise ValueError("Unsupported native target")
    args = [
        "-DSTARTER_EXTERNAL_SDK_VERSION=" + version,
        "-DSTARTER_SHARED_PACKAGE=ON",
        "-DENABLE_TESTS=OFF",
        "-DSTARTER_ENABLE_HEADLESS_TESTS=ON",
        "-DCMAKE_COMPILE_WARNING_AS_ERROR=ON",
    ]
    spec = json.loads((root / "buildspec.json").read_text(encoding="utf-8"))
    if "native-dock" in spec["starter"]["features"]:
        _, qt = sdk.dependency_dirs(work / ("obs-studio-" + version), target, version)
        args.append("-DQt6_DIR=" + sdk.config_dir(qt, "Qt6").as_posix())
    return args


def inventory(root):
    if root.is_symlink() or not root.is_dir():
        raise ValueError("Expected a regular installed tree")
    result = {}
    for path in root.rglob("*"):
        if path.is_symlink():
            raise ValueError(f"Unexpected symlink: {path}")
        if path.is_file():
            result[path.relative_to(root).as_posix()] = path
        elif not path.is_dir():
            raise ValueError(f"Unexpected file type: {path}")
    return result


def stage_payload(root, installed, payload, target, version):
    binary, data, notice = layout(payload, MODULE, target, version)
    if payload.exists() or payload.is_symlink():
        raise ValueError("Stage must be fresh")
    resources = inventory(root / "data")
    assets = {name: path.read_bytes() for name, path in resources.items()}
    license_bytes = (root / "LICENSE").read_bytes()
    installed_files = inventory(installed)
    mac = target.startswith("macos-")
    if mac:
        source_binary = f"{MODULE}.plugin/Contents/MacOS/{MODULE}"
        source_data = f"{MODULE}.plugin/Contents/Resources"
        info = f"{MODULE}.plugin/Contents/Info.plist"
    else:
        # CMake's upstream install contract stays legacy; only the verified
        # archive layout changes for OBS 33.
        source_binary = f"{MODULE}/bin/64bit/{MODULE}.dll"
        source_data = f"{MODULE}/data"
    expected = {source_binary, *(f"{source_data}/{name}" for name in assets)}
    if mac:
        expected.add(info)
    if installed_files.keys() != expected:
        raise ValueError(f"Unexpected installed payload: {installed_files.keys() ^ expected}")
    source = installed_files[source_binary]
    if not source.stat().st_size:
        raise ValueError("Empty module")
    for name, value in assets.items():
        if installed_files[f"{source_data}/{name}"].read_bytes() != value:
            raise ValueError(f"Changed resource: {name}")
    if mac:
        values = plistlib.loads(installed_files[info].read_bytes())
        spec = json.loads((root / "buildspec.json").read_text(encoding="utf-8"))
        if (values.get("CFBundleExecutable") != MODULE
                or values.get("CFBundlePackageType") != "BNDL"
                or values.get("CFBundleIdentifier") != spec["platformConfig"]["macos"]["bundleId"]):
            raise ValueError("Incorrect installed bundle metadata")
    binary.parent.mkdir(parents=True)
    shutil.copy2(source, binary)
    for name, value in assets.items():
        dest = data / name
        dest.parent.mkdir(parents=True, exist_ok=True)
        shutil.copy2(installed_files[f"{source_data}/{name}"], dest)
    notice.parent.mkdir(parents=True, exist_ok=True)
    notice.write_bytes(license_bytes)
    if mac:
        shutil.copy2(installed_files[info], binary.parent.parent / "Info.plist")
    verified = verify_payload(payload, MODULE, target, version, assets, license_bytes)
    if verified.read_bytes() != source.read_bytes():
        raise ValueError("Module bytes changed during staging")
    return verified

def native_test_environment(work, target, version, profile):
    prefix = work / "sdk"
    deps = sdk.dependency_dirs(work / ("obs-studio-" + version), target, version)
    return sdk.library_environment(prefix, deps, target, profile=profile)


def verify_headless_tests(build, binary, data, environment, target=None):
    required = ("logging-format", "module-load", "soma-inventory", "soma-llama-client", "soma-memory-client", "soma-context", "soma-prompt-context", "soma-runtime", "soma-peer", "soma-managed-model", "soma-stream-client", "soma-mcp", "soma-model-profiles", "soma-obs-actions", "soma-creative", "soma-agents", "soma-audience", "soma-inspection", "soma-dispatch")
    if target is not None and target.startswith("linux-"):
        required += ("soma-gpu-admission",)
    env = {**environment, "STARTER_TEST_MODULE_BINARY": str(binary.resolve()),
           "STARTER_TEST_MODULE_DATA": str(data.resolve())}
    with tempfile.TemporaryDirectory(prefix="starter-native-ctest-") as tmp:
        native_ctest.run(build, Path(tmp) / "evidence", "RelWithDebInfo", len(required),
                         required=required, select_required=True, env=env)
    print("Verified native headless Soma headless and staged module CTests", flush=True)


def stage(root, installed, payload, target, version):
    work = installed.parent
    if payload.exists() or payload.is_symlink():
        raise ValueError("Stage must be fresh")
    with tempfile.TemporaryDirectory(prefix="starter-native-stage-", dir=work) as tmp:
        private = Path(tmp)
        candidate = private / "payload"
        profile = private / "profile"
        profile.mkdir()
        binary = stage_payload(root, installed, candidate, target, version)
        _, data, _ = layout(candidate, MODULE, target, version)
        if target.startswith("macos-"):
            # Arm64 requires a valid ad-hoc signature for native loading.
            sdk.run("codesign", "--force", "--sign", "-", candidate / f"{MODULE}.plugin")
            sdk.run("codesign", "--verify", "--strict", candidate / f"{MODULE}.plugin")
        verify_headless_tests(work / "build", binary, data,
                              native_test_environment(work, target, version, profile), target)
        candidate.rename(payload)
    return layout(payload, MODULE, target, version)[0]
