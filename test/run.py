#!/usr/bin/env python3
"""Tests the lamp logic of the ESPHome YAML on a PC. Needs clang++ (or CXX) and Python 3.

    python3 test/run.py            run the tests
    python3 test/run.py --wiring   only check how the YAML calls the tested code
"""
import os
import re
import subprocess
import sys
import tempfile

import extract

HERE = os.path.dirname(os.path.abspath(__file__))
YAML = os.path.join(HERE, "..", "config", "esphome", "esphome-web-889c5c.yaml")


def check_wiring(text):
    """The simulated board assumes these calls; the C++ part cannot see them."""
    call = r"\s*- script\.execute: evaluate_lights\n"
    for name in ("ha_low_on", "ha_low_off", "ha_high_on", "ha_high_off", "touch_press", "touch_release"):
        assert re.search(rf"// \[test {name}\]\n(?:.*\n)*?\s*// \[end\]\n{call}", text), name
    assert re.search(rf"- interval: 250ms\n    then:\n{call}", text)
    assert re.search(r"- interval: 10s\n    then:\n      - lambda: \|-\n\s*// \[test sun_check\]\n", text)
    assert re.search(r"^sun:\n  id: sun_pos\n  latitude: \$\{latitude\}\n  longitude: \$\{longitude\}\n"
                     r"  time_id: sntp_time\n", text, re.M)
    assert re.search(r"id: ambient_raw\n    internal: true\n    update_interval: 250ms\n", text)
    pir = re.search(r"id: pir_pin\n(?:.*\n)*?\n", text)[0]
    assert "filters" not in pir
    for event in ("on_press", "on_release"):
        assert re.search(rf"{event}:\n      then:\n{call}", pir), event
    touch = re.search(r"id: touch_override\n(?:.*\n)*?\n", text)[0]
    assert "- delayed_on: 250ms\n      - delayed_off: 150ms\n" in touch
    for number in ("cfg_day_dark", "cfg_day_bright", "cfg_night_dark", "cfg_night_bright"):
        assert re.search(rf"id: {number}\n(?:    .*\n)*?    on_value:\n(?:.*\n){{2}}"
                         r"            id: amb_dark\n            value: '-1'\n", text), number
    # Every id() used in a lambda exists, and nothing outside evaluate_lights writes the outputs.
    known = set(re.findall(r"^ *(?:- )?id: (\w+)", text, re.M))
    used = set(re.findall(r"\bid\((\w+)\)", text))
    assert used <= known, used - known
    assert len(re.findall(r"id\(out_\w+\)\.turn_", text)) == 4


def main():
    with open(YAML) as f:
        text = f.read()
    check_wiring(text)
    print("wiring ok")
    if "--wiring" in sys.argv:
        return 0
    with tempfile.TemporaryDirectory() as tmp:
        with open(os.path.join(tmp, "logic.h"), "w") as f:
            f.write(extract.convert(text))
        exe = os.path.join(tmp, "tests")
        subprocess.run([os.environ.get("CXX", "clang++"), "-std=gnu++20", "-O2", "-Wall", "-Wextra", "-Werror",
                        "-I", tmp, "-I", HERE, os.path.join(HERE, "tests.cpp"), "-o", exe], check=True)
        return subprocess.run([exe]).returncode


if __name__ == "__main__":
    sys.exit(main())
