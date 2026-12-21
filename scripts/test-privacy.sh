#!/usr/bin/env bash
# Run a separate audio graph with two null nodes. No microphone is opened.
set -euo pipefail
test -x "$1"
dir=$(mktemp -d /tmp/luma-privacy.XXXXXXXX)
export PIPEWIRE_RUNTIME_DIR="$dir" XDG_RUNTIME_DIR="$dir" PIPEWIRE_REMOTE=pipewire-0
export XDG_CONFIG_HOME="$dir/config" XDG_STATE_HOME="$dir/state"
unset DBUS_SESSION_BUS_ADDRESS PIPEWIRE_CONFIG_DIR PIPEWIRE_CONFIG_NAME
pipewire >"$dir/server.log" 2>&1 &
server=$!
cleanup() {
    if [[ -n ${linker:-} ]]; then
        kill "$linker" 2>/dev/null || true
        wait "$linker" 2>/dev/null || true
    fi
    kill "$server" 2>/dev/null || true
    wait "$server" 2>/dev/null || true
    rm -rf -- "$dir"
}
trap cleanup EXIT
for _ in {1..75}; do
    [[ -S "$dir/pipewire-0" ]] && break
    sleep .04
done
[[ -S "$dir/pipewire-0" ]] || { cat "$dir/server.log"; exit 1; }
pw-cli create-node adapter '{ factory.name=support.null-audio-sink node.name=FakeMic media.class=Audio/Source/Virtual object.linger=true audio.position=[ MONO ] adapter.auto-port-config={ mode=dsp monitor=true position=preserve } }'
pw-cli create-node adapter '{ factory.name=support.null-audio-sink node.name=FakeApp application.name="Luma synthetic input" media.class=Stream/Input/Audio object.linger=true audio.position=[ MONO ] adapter.auto-port-config={ mode=dsp monitor=false position=preserve } }'
(
    sleep .35
    pw-link FakeMic:capture_MONO FakeApp:input_MONO
    sleep 1.5
    pw-link -d FakeMic:capture_MONO FakeApp:input_MONO
) &
linker=$!
LUMA_TEST_PIPEWIRE=1 LUMA_TEST_CAPTURE=1 "$1" passiveMonitor
wait "$linker"
linker=
