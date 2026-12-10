#!/usr/bin/env python3
"""Verify source selection from the real generated AMD64 makefile."""

from pathlib import Path
import sys


def main():
    config = Path(sys.argv[1])
    selected = sys.argv[2:]
    assert selected, "config selected no kernel objects"
    assert len(selected) == len(set(selected)), "duplicate source"
    available = set()
    required = set()
    for path in (config / "conf/files", config / "conf/amd64/files"):
        for line in path.read_text().splitlines():
            words = line.split()
            if not words or words[0].startswith(("#", "OPTIONS/")):
                continue
            available.add(words[0])
            if words[1] == "standard":
                required.add(words[0])
    assert set(selected) <= available, "source not in config files"
    assert required <= set(selected), "config dropped a standard source"
    assert "kern/lock.c" in selected, "cpus-dependent lock source missing"
    assert "amd64/start.S" in selected, "uppercase assembly not selected"
    assert "./mach/mach_port_server.c" in selected, "generated source provenance lost"
    print(f"Config-selected kernel sources: {len(selected)} (manifest PASS)")


if __name__ == "__main__":
    main()
