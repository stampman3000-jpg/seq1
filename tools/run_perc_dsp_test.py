#!/usr/bin/env python3
"""Build and run the offline Perc voice test using the app's CMake objects.

Optional --baseline compiles a saved Audio_Engine.cpp and verifies that FM
and Dual render hashes match exactly. String's intentional +3 dB gain is
checked separately by run_audio_character_test.py.
"""
from __future__ import annotations

import argparse
import re
import shlex
import shutil
import subprocess
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
TEST_SOURCE = ROOT / "tools/test_perc_dsp.cpp"


def run(command: list[str], cwd: Path = ROOT) -> str:
    result = subprocess.run(command, cwd=cwd, text=True, capture_output=True, timeout=120)
    if result.returncode:
        raise RuntimeError(
            f"Command failed ({result.returncode}): {shlex.join(command)}\n"
            f"{result.stdout}{result.stderr}"
        )
    return result.stdout


def cmake_flags(path: Path) -> tuple[list[str], list[str], list[str]]:
    values = {}
    for line in path.read_text().splitlines():
        match = re.fullmatch(r"(CXX_DEFINES|CXX_INCLUDES|CXX_FLAGS) = (.*)", line)
        if match:
            values[match.group(1)] = shlex.split(match.group(2))
    return (values["CXX_DEFINES"], values["CXX_INCLUDES"], values["CXX_FLAGS"])


def compile_and_link(
    source: Path, destination: Path, temporary: Path, flags: tuple[list[str], list[str], list[str],],
    link_command: list[str], build_dir: Path,
) -> None:
    cxx = link_command[0]
    compiler_flags = [*flags[0], *flags[1], *flags[2]]
    if source.resolve() == (ROOT / "src/Audio_Engine.cpp").resolve():
        compiler_flags.append("-DSEQ1_TEST_STARTUP_POLL")
    main_object = temporary / "main_renamed.o"
    test_object = temporary / (destination.stem + ".o")
    if not main_object.exists():
        run([cxx, *compiler_flags, "-Dmain=seq1_original_main", "-c",
             str(ROOT / "src/main.cpp"), "-o", str(main_object)])
    # Pass the literal C preprocessor string token as one argument.
    run([cxx, *compiler_flags, f'-DAUDIO_ENGINE_SOURCE="{source}"', "-c",
         str(TEST_SOURCE), "-o", str(test_object)])
    command = link_command.copy()
    for i, arg in enumerate(command):
        if arg.endswith("/src/main.cpp.o"):
            command[i] = str(main_object)
        elif arg.endswith("/src/Audio_Engine.cpp.o"):
            command[i] = str(test_object)
        elif arg == "-o" and i + 1 < len(command):
            command[i + 1] = str(destination)
    if str(main_object) not in command or str(test_object) not in command:
        raise RuntimeError("Unexpected CMake link command: main/audio objects not found")
    run(command, cwd=build_dir)


def guard_hashes(output: str) -> dict[str, str]:
    hashes = dict(re.findall(r"^GUARD (FM|DUAL|COMB) hash=(\d+)", output, re.MULTILINE))
    if len(hashes) != 3:
        raise RuntimeError("Missing protected-engine hashes in test output")
    return hashes


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--build-dir", type=Path, default=ROOT / "build")
    parser.add_argument("--baseline", type=Path,
                        help="saved Audio_Engine.cpp, e.g. /tmp/soundboy-start/Audio_Engine.cpp")
    args = parser.parse_args()
    build_dir = args.build_dir.resolve()
    if not build_dir.exists():
        print(run(["cmake", "-S", str(ROOT), "-B", str(build_dir), "-G", "Unix Makefiles"]))
    print(run(["cmake", "--build", str(build_dir), "-j4"]))
    link_file = build_dir / "CMakeFiles/seq1.dir/link.txt"
    flags_file = build_dir / "CMakeFiles/seq1.dir/flags.make"
    if not link_file.exists() or not flags_file.exists():
        raise RuntimeError("This runner requires a CMake Unix Makefiles build directory")
    link_command = shlex.split(link_file.read_text())
    flags = cmake_flags(flags_file)
    with tempfile.TemporaryDirectory(prefix="soundboy-perc-test-") as directory:
        temporary = Path(directory)
        current_binary = temporary / "perc_current"
        compile_and_link(ROOT / "src/Audio_Engine.cpp", current_binary, temporary,
                         flags, link_command, build_dir)
        output_dir = build_dir / "engine-previews/audio"
        output = run([str(current_binary), str(output_dir)])
        print(output, end="")
        current_guards = guard_hashes(output)
        if args.baseline:
            baseline = args.baseline.resolve()
            if not baseline.is_file():
                raise FileNotFoundError(baseline)
            # Audio_Engine.cpp has a relative ../miniaudio.h include. Stage a
            # source tree with that header while resolving other headers via
            # CMake's include path, without modifying the saved baseline.
            staged_src = temporary / "baseline/src"
            staged_src.mkdir(parents=True)
            staged_audio = staged_src / "Audio_Engine.cpp"
            shutil.copy2(baseline, staged_audio)
            (temporary / "baseline/miniaudio.h").symlink_to(ROOT / "miniaudio.h")
            baseline_binary = temporary / "perc_baseline"
            compile_and_link(staged_audio, baseline_binary, temporary,
                             flags, link_command, build_dir)
            baseline_output = run([str(baseline_binary), "--guard-only"])
            print(baseline_output, end="")
            baseline_guards = guard_hashes(baseline_output)
            for name in ("FM", "DUAL"):
                if current_guards[name] != baseline_guards[name]:
                    raise RuntimeError(f"Protected-engine audio changed: {name}")
            print("Protected-engine hashes match saved baseline: FM, Dual")
            if current_guards["COMB"] != baseline_guards["COMB"]:
                print("String differs intentionally; run run_audio_character_test.py to verify its +3 dB trim.")
        print(f"Perc DSP checks passed; WAV renders: {output_dir}")


if __name__ == "__main__":
    main()
