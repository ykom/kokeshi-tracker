#!/bin/sh
cd "$(dirname "$0")/Kokeshi" || exit 1
./kokeshi > out.txt 2>&1
