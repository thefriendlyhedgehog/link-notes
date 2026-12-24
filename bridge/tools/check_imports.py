#!/usr/bin/env python3
"""Fail the build if the bridge calls a function that nothing on the console provides.

The linker ignores unresolved names, so a compiler helper from libgcc (popcount, 128-bit
division, ...) would become a jump to address 0 and crash the game.

Usage: check_imports.py <nm> <bridge.elf>
"""
import subprocess
import sys

KNOWN = {"_ZN2nn2sm10InitializeEv", "_ZN2nn2sm16GetServiceHandleEPNS_3svc6HandleEPKcm"}  # nnSdk

out = subprocess.run([sys.argv[1], "-u", sys.argv[2]], check=True, capture_output=True, text=True).stdout
bad = {line.split()[-1] for line in out.splitlines() if line.strip()} - KNOWN
if bad:
    sys.exit(f"{sys.argv[2]} calls functions that do not exist on the console: {', '.join(sorted(bad))}")
