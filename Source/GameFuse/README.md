# Implementation Notes

Everything public is a game instance subsystem under `Public/Subsystems/`:

- `GameFuseManager` - game setup, game variables, store items, leaderboards, server time, `CatchErrors` / `SendError`
- `GameFuseUser` - sign up / sign in / sign in with Steam / link a Steam account, score, credits, attributes, purchased store items, leaderboard entries
- `GameFuseFriends`, `GameFuseGroups`, `GameFuseChat`, `GameFuseRounds` - the social features (`GameFuseFriends` also fetches Steam friends who play the game, and keeps that answer for 60 seconds)
- `GameFuseMultiplayer` - realtime rooms (`Objects/GameFuseRoom`)
- `GameFuseP2PMultiplayer` - P2P Multiplayer: GameFuse matches the players, one player's game is the host, and every message passes through a GameFuse multiplayer server that only forwards it (`Objects/GameFuseP2PSession`)
  - Before every join the core (`Private/Multiplayer/Core/GFP2PClient`) asks `GET /api/v3/p2p/config`. Transport `relay` joins through the multiplayer server (`GFP2PRelayLink`, built on the room-code client). No transport (multiplayer off, or a game that runs room code) fails with `not_enabled` or `wrong_setup`; any other transport fails with `wrong_setup` and says to update the plugin.
  - `UGameFuseP2PSession::End` sends the results to the multiplayer server, which saves them and closes the room: `OnClosed` with `ended` follows. `OnEndFailed` (and `GetLastError`) fire when the results are too long to send, and the session stays open. A `Lock` or `Kick` that cannot be sent also reaches `GetLastError` and the log.
  - Every player's options are in `GetPlayers()`.
  - Tested on a Mac with Unreal Engine 5.9 (`Tests/Standalone/run_tests.sh`, `Tests/Interop/run_unreal_p2p_tests.sh`); the other platforms and engine versions use the same code but the tests were not run on them.

Each subsystem has C++ functions that take a typed callback, and `BP_` functions (the Blueprint nodes) that take an `FBP_GFApiCallback`.

### API Access Classes

- `API/APIRequestHandler` - sends the HTTP request, tracks it by request ID and calls the callback with an `FGFAPIResponse`. It also keeps why the last request failed: `GetLastError()` (the `error` text of a JSON error answer), `GetLastErrorCode()` (HTTP code) and `GetLastErrorName()` (the answer's `code`, for example `steam_ticket_refused`)
- `API/CoreAPIHandler`, `UserAPIHandler`, `FriendsAPIHandler`, `GroupsAPIHandler`, `ChatAPIHandler`, `RoundsAPIHandler` - build the request for each endpoint

### Data

- `Library/GameFuseStructLibrary.h` - the structs (`FGFUserData`, `FGFGroup`, ...). `FGFUserData.SteamId` is only filled for the signed-in player and for Steam friends; other players carry `SteamName` and `SteamAvatarUrl`. The saved sign in (`Objects/GameFuseSignData`) holds the whole `FGFUserData`, Steam fields included
- `Library/GameFuseUtilities` - JSON to struct conversion

Docs: https://docs.gamefuse.co
