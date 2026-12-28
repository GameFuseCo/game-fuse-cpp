#!/bin/sh
# Runs the P2P Multiplayer automation tests inside Unreal Engine (Mac): real WebRTC data channels
# between two Unreal sessions, and between an Unreal session and a player of the GameFuse
# JavaScript SDK in Node (once with the Node player as the host, once with the Unreal one).
#
#   UE_ROOT=/Users/Shared/Epic\ Games/UE_5.9 Tests/Interop/run_unreal_p2p_tests.sh
#
# It copies the plugin into a small project in a work folder, builds it for the editor, starts the
# GameFuse multiplayer test stack and runs GameFuse.P2P.Session.ConnectFailed (which needs no stack),
# GameFuse.P2P.Direct.TwoSessions and GameFuse.P2P.Direct.Interop.
#
#   UE_ROOT                    the engine (default /Users/Shared/Epic Games/UE_5.9)
#   GAMEFUSE_MULTIPLAYER_DIR   game-fuse-rails/multiplayer (default ../game-fuse-rails/multiplayer)
#   GAMEFUSE_JS_DIR            game-fuse-js, with node-datachannel installed (default ../game-fuse-js)
#   GFMP_RAILS_PORT, GFMP_HOST_PORT   the stack's ports (default 3193, 2693)
#   GFP2P_WORK                 the work folder (default gamefuse-p2p-unreal in the temp folder)
set -u
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
UE_ROOT="${UE_ROOT:-/Users/Shared/Epic Games/UE_5.9}"
MULTIPLAYER_DIR="${GAMEFUSE_MULTIPLAYER_DIR:-$ROOT/../game-fuse-rails/multiplayer}"
JS_DIR="${GAMEFUSE_JS_DIR:-$ROOT/../game-fuse-js}"
RAILS_PORT="${GFMP_RAILS_PORT:-3193}"
HOST_PORT="${GFMP_HOST_PORT:-2693}"
# (The real path: the engine's build tool does not follow a folder that is a link, as /tmp is on a Mac.)
WORK="${GFP2P_WORK:-$(cd "${TMPDIR:-/tmp}" && pwd -P)/gamefuse-p2p-unreal}"
SDK="$JS_DIR/V3/gameFuseP2PMultiplayer.js"
DOTNET="$(ls -d "$UE_ROOT"/Engine/Binaries/ThirdParty/DotNet/*/mac-arm64/dotnet 2>/dev/null | tail -1)"
for NEEDED in "$UE_ROOT/Engine/Binaries/Mac/UnrealEditor-Cmd" "$MULTIPLAYER_DIR/scripts/test-stack.mjs" "$SDK" "$DOTNET"; do
	if [ ! -e "$NEEDED" ]; then
		echo "Not found: $NEEDED (see the settings at the top of this script)"
		exit 2
	fi
done

# The project, with a copy of the plugin. (No EngineVersion in the copy: the editor asks before
# loading a plugin made for another engine version, and nobody is there to answer.)
mkdir -p "$WORK/Plugins/GameFuse"
printf '{\n\t"FileVersion": 3,\n\t"EngineAssociation": "",\n\t"Plugins": [ { "Name": "GameFuse", "Enabled": true } ]\n}\n' > "$WORK/HostProject.uproject"
rsync -a --delete --exclude /.git --exclude /Binaries --exclude /Intermediate --exclude /Tests "$ROOT/" "$WORK/Plugins/GameFuse/"
sed -i "" '/"EngineVersion"/d' "$WORK/Plugins/GameFuse/GameFuse.uplugin"

echo "== building the plugin for the editor (log: $WORK/build.log)"
if ! "$DOTNET" "$UE_ROOT/Engine/Binaries/DotNET/UnrealBuildTool/UnrealBuildTool.dll" UnrealEditor Mac Development -Project="$WORK/HostProject.uproject" -plugin="$WORK/Plugins/GameFuse/GameFuse.uplugin" -noubtmakefiles -nohotreload -architecture=arm64 -WaitMutex > "$WORK/build.log" 2>&1; then
	grep -n "error" "$WORK/build.log" | head -40
	echo "The build failed."
	exit 1
fi

echo "== starting the test stack"
(cd "$MULTIPLAYER_DIR" && exec node scripts/test-stack.mjs --rails-port "$RAILS_PORT" --host-port "$HOST_PORT" --p2p-fast) > "$WORK/stack.log" 2>&1 &
STACK_PID=$!
NODE_PID=""
trap 'kill $STACK_PID $NODE_PID 2>/dev/null' EXIT
TRIES=0
until grep -q '"ready":true' "$WORK/stack.log" 2>/dev/null; do
	TRIES=$((TRIES + 1))
	if [ $TRIES -gt 100 ] || ! kill -0 $STACK_PID 2>/dev/null; then
		cat "$WORK/stack.log"
		echo "The test stack did not start."
		exit 1
	fi
	sleep 0.2
done
READY="$(grep '"ready":true' "$WORK/stack.log")"
value() { printf '%s' "$READY" | sed -E "s/.*\"$1\":\"?([^\",}]*)\"?.*/\1/"; }
API="$(value apiUrl)"
GAME_ID="$(value p2pGameId)"
GAME_TOKEN="$(value p2pGameToken)"

FAILED=0
# run_test <label> <test> <log> [more editor arguments]
run_test() {
	LABEL="$1"; TEST="$2"; LOG="$3"; shift; shift; shift
	(cd "$WORK" && "$UE_ROOT/Engine/Binaries/Mac/UnrealEditor-Cmd" "$WORK/HostProject.uproject" -ExecCmds="Automation RunTests $TEST; Quit" -TestExit="Automation Test Queue Empty" -unattended -nullrhi -nosplash -nosound -NoPause -stdout -FullStdOutLogOutput -GameFuseP2PApi="$API" -GameFuseP2PGameId="$GAME_ID" -GameFuseP2PGameToken="$GAME_TOKEN" "$@") > "$LOG" 2>&1
	grep "LogAutomationController: " "$LOG" | grep -v "Sending\|Clearing\|Ignoring\|Received\|Requesting\|tests available\|BeginEvents\|EndEvents" | sed -E 's/^.*LogAutomationController: (Display: |Error: )?/    /'
	if grep -q "Test Completed. Result={Success}" "$LOG" && ! grep -q "Result={Fail}" "$LOG"; then
		echo "  pass  $LABEL"
	else
		echo "  FAIL  $LABEL (log: $LOG)"
		FAILED=$((FAILED + 1))
	fi
}
# node_player <role> <queue> <log>
node_player() {
	node "$ROOT/Tests/Interop/node-player.mjs" --sdk "$SDK" --api "$API" --game-id "$GAME_ID" --game-token "$GAME_TOKEN" --queue "$2" --role "$1" > "$3" 2>&1 &
	NODE_PID=$!
}
node_result() {
	if wait $NODE_PID; then
		echo "  pass  $1"
	else
		cat "$2"
		echo "  FAIL  $1"
		FAILED=$((FAILED + 1))
	fi
	NODE_PID=""
}

echo "== a session on a link made in the test"
run_test "Unreal: On Connect Failed reaches the host's game" GameFuse.P2P.Session.ConnectFailed "$WORK/connect-failed.log"

echo "== two Unreal sessions"
run_test "Unreal: two sessions, direct, over WebRTC" GameFuse.P2P.Direct.TwoSessions "$WORK/two-sessions.log"

echo "== an Unreal session and a JavaScript SDK player: the JavaScript player is the host"
QUEUE="interop-js-host-$$"
node_player host "$QUEUE" "$WORK/node-host.log"
run_test "Unreal: client of a JavaScript SDK host" GameFuse.P2P.Direct.Interop "$WORK/interop-js-host.log" -GameFuseP2PQueue="$QUEUE"
node_result "JavaScript SDK: host of an Unreal client" "$WORK/node-host.log"

echo "== an Unreal session and a JavaScript SDK player: the Unreal player is the host"
QUEUE="interop-unreal-host-$$"
node_player client "$QUEUE" "$WORK/node-client.log"
run_test "Unreal: host of a JavaScript SDK client" GameFuse.P2P.Direct.Interop "$WORK/interop-unreal-host.log" -GameFuseP2PQueue="$QUEUE"
node_result "JavaScript SDK: client of an Unreal host" "$WORK/node-client.log"

echo
echo "$((6 - FAILED)) passed, $FAILED failed"
[ $FAILED -eq 0 ]
