#!/bin/sh
# Onion OS starts this from the App menu.
cd "$(dirname "$0")"
./byteling > log.txt 2>&1
