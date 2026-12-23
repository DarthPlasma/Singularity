#!/bin/zsh
# The pictures of the manual, in docs/manuale/raw/ (not in git): the app's own
# demos, drawn twice as dense without a window. build.py makes them small.
#   zsh docs/manuale/figure.sh
cd "${0:A:h}/../.."
RAW=docs/manuale/raw
mkdir -p $RAW
APP=build-qt/Singularity.app/Contents/MacOS/Singularity
export QT_SCALE_FACTOR=2 QT_QPA_PLATFORM=offscreen
$APP --demo-shots $RAW "$PWD/tests/data" >/dev/null 2>&1 &
$APP --demo-figures $RAW >/dev/null 2>&1 &
$APP --demo-mcp $RAW >/dev/null 2>&1 &
$APP --demo-methods $RAW >/dev/null 2>&1 &
$APP --demo-graphs $RAW >/dev/null 2>&1 &
$APP --demo-peaks $RAW >/dev/null 2>&1 &
$APP --demo-sheets $RAW >/dev/null 2>&1 &
$APP --demo-scripts $RAW >/dev/null 2>&1 &
$APP --demo-report $RAW "$PWD/examples" >/dev/null 2>&1 &
wait
ls $RAW/*.png | wc -l
