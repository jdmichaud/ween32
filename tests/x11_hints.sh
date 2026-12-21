#!/bin/sh
# A fixed window that changes its own size tells the window manager its new
# size. An alert is opened at one size and then sized to its text: with the
# hints left at the first size, a window manager that respects them kept the
# window there, cut on the right with a band above and below.
#
# Needs a real X server: run by `make test-x11`, skipped without Xvfb, xprop
# and xdotool.
for tool in Xvfb xprop xdotool; do
    command -v $tool >/dev/null 2>&1 || { echo "skip x11_hints: no $tool"; exit 0; }
done
display=:${WEEN_TEST_DISPLAY:-93}
Xvfb $display -screen 0 800x600x24 >/dev/null 2>&1 &
server=$!
sleep 1
DISPLAY=$display tests/x11_hints_probe &
probe=$!
sleep 2
id=$(DISPLAY=$display xdotool search --name "hints probe" | head -1)
hints=$(DISPLAY=$display xprop -id "$id" WM_NORMAL_HINTS)
kill $probe $server 2>/dev/null
wait 2>/dev/null
if echo "$hints" | grep -q "minimum size: 330 by 104" &&
    echo "$hints" | grep -q "maximum size: 330 by 104"; then
    echo "ok   a fixed window resized by itself gives its new size as the only one"
    exit 0
fi
echo "FAIL a fixed window resized by itself gives its new size as the only one"
echo "$hints"
exit 1
