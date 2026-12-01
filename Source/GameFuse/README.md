# Implementation Notes

Everything public is a game instance subsystem under `Public/Subsystems/`:

- `GameFuseManager` - game setup, game variables, store items, leaderboards, server time, `CatchErrors` / `SendError`
- `GameFuseUser` - sign up / sign in, score, credits, attributes, purchased store items, leaderboard entries
- `GameFuseFriends`, `GameFuseGroups`, `GameFuseChat`, `GameFuseRounds` - the social features
- `GameFuseMultiplayer` - realtime rooms (`Objects/GameFuseRoom`)

Each subsystem has C++ functions that take a typed callback, and `BP_` functions (the Blueprint nodes) that take an `FBP_GFApiCallback`.

### API Access Classes

- `API/APIRequestHandler` - sends the HTTP request, tracks it by request ID and calls the callback with an `FGFAPIResponse`
- `API/CoreAPIHandler`, `UserAPIHandler`, `FriendsAPIHandler`, `GroupsAPIHandler`, `ChatAPIHandler`, `RoundsAPIHandler` - build the request for each endpoint

### Data

- `Library/GameFuseStructLibrary.h` - the structs (`FGFUserData`, `FGFGroup`, ...)
- `Library/GameFuseUtilities` - JSON to struct conversion

Docs: https://docs.gamefuse.co
