# Implementation Notes

Everything public is a game instance subsystem under `Public/Subsystems/`:

- `GameFuseManager` - game setup, game variables, store items, leaderboards, server time, `CatchErrors` / `SendError`
- `GameFuseUser` - sign up / sign in, score, credits, attributes, purchased store items, leaderboard entries
- `GameFuseFriends`, `GameFuseGroups`, `GameFuseChat`, `GameFuseRounds` - the social features
- `GameFuseMultiplayer` - realtime rooms (`Objects/GameFuseRoom`)
- `GameFuseP2PMultiplayer` - P2P Multiplayer: GameFuse matches the players, they send game data to each other, one player's game is the host (`Objects/GameFuseP2PSession`)
  - Players stop calling GameFuse once they are connected: the core (`Private/Multiplayer/Core/GFP2PDirectLink`) calls the room's `sync` only while a player is still connecting, while the room still takes players, and after a connection drops.
  - `UGameFuseP2PSession::End` asks GameFuse first. `OnClosed` with `ended` follows when the results are saved; `OnEndFailed` (and `GetLastError`) when they are not, and the session stays open. A failed `Lock` or `Kick` also reaches `GetLastError` and the log.
  - On the relay setup every player's options are in `GetPlayers()`, as on the P2P setup.
  - A join the plan does not allow fails with `Error.Code` `plan_limit`; a platform with no engine WebRTC library fails direct joins with `no_direct` (the build prints one warning line for it).
  - Real WebRTC was run on a Mac with Unreal Engine 5.9 (`Tests/Interop/run_unreal_p2p_tests.sh`); the other platforms and engine versions are built but not run.

Each subsystem has C++ functions that take a typed callback, and `BP_` functions (the Blueprint nodes) that take an `FBP_GFApiCallback`.

### API Access Classes

- `API/APIRequestHandler` - sends the HTTP request, tracks it by request ID and calls the callback with an `FGFAPIResponse`
- `API/CoreAPIHandler`, `UserAPIHandler`, `FriendsAPIHandler`, `GroupsAPIHandler`, `ChatAPIHandler`, `RoundsAPIHandler` - build the request for each endpoint

### Data

- `Library/GameFuseStructLibrary.h` - the structs (`FGFUserData`, `FGFGroup`, ...)
- `Library/GameFuseUtilities` - JSON to struct conversion

Docs: https://docs.gamefuse.co
