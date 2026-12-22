"""Before anything is built: iot.json as a C++ string for the scenarios sketch."""
from pathlib import Path


def pytest_configure(config):
    folder = Path(__file__).parent / "scenarios"
    text = (folder / "iot.json").read_text(encoding="utf-8")
    # Pieces: some compilers limit the length of one string literal.
    pieces = [text[i:i + 8000] for i in range(0, len(text), 8000)]
    out = "#pragma once\nstatic const char SCENARIOS[] =\n" + "\n".join(f'R"SK({p})SK"' for p in pieces) + ";\n"
    target = folder / "scenarios.h"
    if not target.exists() or target.read_text(encoding="utf-8") != out:
        target.write_text(out, encoding="utf-8")
