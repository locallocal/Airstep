"""Opt-in monotonic timings. Call sites use only fixed labels and numeric values."""
import os
import sys
from time import monotonic

ENABLED = os.getenv("AIRSTEP_TIMINGS") == "1"


def count(name, value=1):
    if ENABLED:
        print(f"computer_use {name}={value:.2f}", file=sys.stderr, flush=True)


def elapsed(name, start, status="ok", *, end=None):
    if ENABLED:
        end = monotonic() if end is None else end
        print(f"computer_use {name}_ms={(end-start)*1000:.2f} status={status}",
              file=sys.stderr, flush=True)
