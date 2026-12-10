#!/usr/bin/env python3
"""Empty placeholder for DF fix_ea_index.py (only targeted dwarfort 0x20b585c)."""
import collections
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from lift_common import run_pass  # noqa: E402


def run(lines):
    return lines, collections.Counter()


if __name__ == "__main__":
    run_pass("ea_index", run, sys.argv)
