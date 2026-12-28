# Implementation Notes

Everything public is a game instance subsystem under `Public/Subsystems/`:

- `GameFuseManager` - game setup, game variables, store items, leaderboards, server time, `CatchErrors` / `SendError`
- `GameFuseUser` - sign up / sign in / sign in with Steam / link a Steam account, score, credits, attributes, purchased store items, leaderboard entries
- `GameFuseFriends`, `GameFuseGroups`, `GameFuseChat`, `GameFuseRounds` - the social features (`GameFuseFriends` also fetches Steam friends who play the game, and keeps that answer for 60 seconds)
- `GameFuseMultiplayer` - realtime rooms (`Objects/GameFuseRoom`)

Each subsystem has C++ functions that take a typed callback, and `BP_` functions (the Blueprint nodes) that take an `FBP_GFApiCallback`.

### API Access Classes

- `API/APIRequestHandler` - sends the HTTP request, tracks it by request ID and calls the callback with an `FGFAPIResponse`. It also keeps why the last request failed: `GetLastError()` (the `error` text of a JSON error answer), `GetLastErrorCode()` (HTTP code) and `GetLastErrorName()` (the answer's `code`, for example `steam_ticket_refused`)
- `API/CoreAPIHandler`, `UserAPIHandler`, `FriendsAPIHandler`, `GroupsAPIHandler`, `ChatAPIHandler`, `RoundsAPIHandler` - build the request for each endpoint

### Data

- `Library/GameFuseStructLibrary.h` - the structs (`FGFUserData`, `FGFGroup`, ...). `FGFUserData.SteamId` is only filled for the signed-in player and for Steam friends; other players carry `SteamName` and `SteamAvatarUrl`. The saved sign in (`Objects/GameFuseSignData`) holds the whole `FGFUserData`, Steam fields included
- `Library/GameFuseUtilities` - JSON to struct conversion

Docs: https://docs.gamefuse.co
