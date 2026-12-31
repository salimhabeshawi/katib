#!/usr/bin/env bash
# Makes third_party/fonts/STIXTwoMath.ttf: the parts of STIX Two Math that formulas need.
# Usage: math-font.sh STIXTwoMath-Regular.ttf OUTPUT.ttf   (needs pyftsubset, from fonttools)
set -euo pipefail
pyftsubset "$1" --output-file="$2" --layout-features= --no-hinting --drop-tables+=GPOS,GDEF,DSIG --name-IDs=0,1,2,3,4,5,6,13,14 \
  --unicodes="20-7E,A0-FF,131,237,300-304,306-308,30A,30C,338,391-3F6,2010-2026,2032-2037,2057,20D0-20DF,2102-2138,2190-21FF,2200-22FF,2308-230B,231C-231F,23D0,23DC-23E1,25A0-25A1,25B3,25B7,25C1,2660-2663,2713,27C2,27E6-27EF,27F0-27FF,2A00-2A06,2A0C,2A3F,2A7D-2A7E,2AAF-2AB0,1D400-1D7FF"
