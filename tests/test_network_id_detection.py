"""Tester la recherche du NetworkID par écoute : décodage, absence d'émission et reprise radio."""
from pathlib import Path
import subprocess
import tempfile

from cooperative_radio_fixture import FIXTURE, ROOT, extract, write_radio_fixture

DETECTION = ROOT / "tests/fixtures/network-id-detection"
SIGNATURES = (
    "int16_t FrisquetManager::startDetection(",
    "void FrisquetManager::stopDetection(",
    "void FrisquetManager::endDetection(",
    "void FrisquetManager::pollDetection(",
)
FLAGS = ["-Wall", "-Wextra", "-Werror", "-fsanitize=address,undefined", "-fno-omit-frame-pointer", "-g"]

with tempfile.TemporaryDirectory(prefix="ofv-network-id-") as directory:
    temp = Path(directory)
    write_radio_fixture(temp)
    source = (ROOT / "src/FrisquetManager.cpp").read_text()
    (temp / "detection-methods.inc").write_text("\n\n".join(extract(source, name) for name in SIGNATURES) + "\n")
    for standard, test, warnings in (
        ("c++11", ROOT / "tests/network_id_detector_test.cpp", []),
        ("c++17", DETECTION / "test.cpp", ["-Wno-unused-parameter", "-Wno-unused-variable"]),
    ):
        binary = temp / "test"
        subprocess.run(["c++", f"-std={standard}", *FLAGS, *warnings, "-I", str(temp), "-I", str(FIXTURE),
                        "-I", str(ROOT / "src"), str(test), "-o", str(binary)], check=True)
        subprocess.run([str(binary)], check=True)
