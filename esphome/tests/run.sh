#!/bin/sh
# Host tests for the protocol and IO-box logic.
# Needs the ArduinoJson headers, e.g. from an ESPHome build:
#   ARDUINOJSON_DIR=<config>/.esphome/build/<device>/managed_components/bblanchon__arduinojson/src ./run.sh
set -e
cd "$(dirname "$0")"
: "${ARDUINOJSON_DIR:?set ARDUINOJSON_DIR to the directory containing ArduinoJson.h}"
for test in protocol_test iobox_test; do
  g++ -std=c++20 -Wall -Wextra -Werror -I"$ARDUINOJSON_DIR" "$test.cpp" -o "/tmp/biomax_$test"
  "/tmp/biomax_$test"
  echo "$test passed"
done
