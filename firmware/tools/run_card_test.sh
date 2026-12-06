#!/bin/sh
# Desktop test of the SD card code (card.cpp) against a temp folder.
set -e
cd "$(dirname "$0")/.."
g++ -std=c++17 -O1 -g -Wall -Wno-unused-function -Wno-format-truncation -DCARD_HOST_TEST -DCARD_MNT='"/tmp/byteling_card"' \
  -Ibyteling -Itools tools/card_test.cpp byteling/card.cpp byteling/pet.cpp byteling/species.cpp byteling/history.cpp \
  byteling/settings.cpp byteling/sprites.cpp byteling/sprite_data.cpp -o /tmp/byteling_card_test
/tmp/byteling_card_test
