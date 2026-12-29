#!/bin/sh
# Builds and runs every test. Usage: sh tests/run.sh
set -e
cd "$(dirname "$0")/.."
for t in digiface_codec_test digiface_sync_test names_test mixer_test state_test engine_test chain_test reverb_test hub_test pulse16_test routing_test adat_layout_test monitor_test monitor_control_test key_listener_test state_hardening_test control_room_test submix_test meter_test loudness_test remote_midi_test master_solo_test output_checks_test groups_test remote_osc_test osc_feedback_test parity_test mackie_test gapfill_test link_plan_test speakers_test; do
  g++ -std=c++17 -Wall -pthread -o /tmp/wm_$t tests/$t.cpp
  /tmp/wm_$t
done
sh tests/udev_command.sh
