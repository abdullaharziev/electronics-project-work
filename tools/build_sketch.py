"""Builds wokwi/sketch.ino = max9814_core.h + calibration table + glue.
Run from the repo root after running test_host (which writes results/lut.txt)."""
import re
core = open("simulation/max9814_core.h").read()
lut = open("simulation/results/lut.txt").read()
glue = open("wokwi/glue.ino.in").read()
core = re.sub(r'#ifndef MAX9814_CORE_H\n#define MAX9814_CORE_H\n', '', core)
core = core.replace('#endif\n', '', 1) if core.rstrip().endswith('#endif') else core
core = core.rstrip()
if core.endswith('#endif'): core = core[:-6].rstrip()
open("wokwi/sketch.ino", "w").write(glue.replace("@CORE@", core).replace("@LUT@", lut))
print("wrote wokwi/sketch.ino")
