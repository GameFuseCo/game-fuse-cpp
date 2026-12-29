# Welcome to GameFuse

Use GameFuse in your UnrealEngine project to easily add authenticaion, user data, leaderboards, in game stores, realtime multiplayer (rooms that run on the GameFuse multiplayer server) and P2P Multiplayer (one player's game is the host, and a GameFuse multiplayer server passes the messages on) and more all without writing and hosting any servers, or writing any API code. Its never been easier to store your data online! GameFuse is always free for hobby and small indie projects. With larger usage there are metered usage fees.

## What's new

- **3.7.0, P2P Multiplayer works one way, on every network:** one player's game is still the host, and every message now passes through a GameFuse multiplayer server that only forwards it. There is nothing to upload and nothing extra to install, and it works on every network. Connecting players' games directly to each other is gone: it failed on too many real networks. Your game code stays the same: `JoinQueue`, `CreateRoom`, `JoinRoom`, the session's messages, shared state, `Lock`, `Kick`, `End` and `Leave` work as before, and `GetTransport()` now always says `relay`. A room holds 2 to 32 players (it was 16).
  - **Removed** (they only did something for direct connections): `SetIceServers` and the `FGFP2PIceServer` struct, `IsDirectSupported`, `SetNoMatchSeconds` / `GetNoMatchSeconds` (a queue session nobody joins closes with `no_match` after 180 seconds), `SetSyncSeconds`, the session's `OnConnectFailed` / `OnConnectFailedNative` event, and the join error code `no_direct`. Blueprint nodes removed: **Set Ice Servers**, **Is Direct Supported**, **Set No Match Seconds**, **Get No Match Seconds**, the **On Connect Failed** event and the **GF P2P Ice Server** struct. Delete them from your graphs and code; nothing replaces them.
  - The plugin no longer uses Unreal Engine's WebRTC library.
  - A game set to room code on the servers still fails a P2P join with `wrong_setup`; the error text now names one P2P Multiplayer setup. If GameFuse ever names a way of connecting this version does not have, the join fails with `wrong_setup` and says to update the plugin.
- **3.6.1, fixes from a P2P Multiplayer beta test:**
  - The plugin loads on every supported engine version without a question. `GameFuse.uplugin` no longer names one engine version (`EngineVersion`): with it, any other engine version asked "load anyway?", and a run with nobody there to answer started the game without the plugin and without an error. (`Scripts/build_plugin.py` still writes the engine version into each release zip.)
  - `UGameFuseP2PMultiplayer::GetAuthenticationToken()` (Blueprint node **Get Authentication Token**) gives the token of the player the P2P subsystem plays as, a guest's too, so a game can call the GameFuse API as that player (for example to read a leaderboard as a guest). `IsGuest()` (Blueprint node **Is Guest**) tells whether that player is a guest.
  - (The `OnConnectFailed` event added in 3.6.1 was removed in 3.7.0.)
- **3.6.0, P2P Multiplayer:** the new `UGameFuseP2PMultiplayer` subsystem and `UGameFuseP2PSession`, for C++ and Blueprints. GameFuse matches the players and makes the game round, and one player's game is the host. No room code to upload. A match can mix Unreal, Unity and browser players. See [P2P Multiplayer](#p2p-multiplayer) below. (Since 3.7.0 every message passes through a GameFuse multiplayer server.)
- **3.6.0, sign in with Steam:** `UGameFuseUser::SignInWithSteam(Ticket, Callback)` (Blueprint node **Sign In With Steam**) signs a player in with their Steam account, with no email or password; their GameFuse account is made the first time. `UGameFuseUser::LinkSteam(Ticket, Callback)` (Blueprint node **Link Steam Account**) links a Steam account to the signed-in player, for players who already have an email account. `UGameFuseFriends::FetchSteamFriends(Callback, bForce)` (Blueprint node **Fetch Steam Friends**) gives the player's Steam friends who also play your game; its callback is `(bSuccess, SteamFriends, bPrivate)`, the answer is kept for 60 seconds, and `GetSteamFriendsUnavailableReason()` says why the list is empty for a player with no Steam account. `FGFUserData` has `SteamId`, `SteamName` and `SteamAvatarUrl`, and `UGameFuseUser::IsSteamUser(UserData)` (Blueprint node **Is Steam User**) tells whether a player has a Steam account. `GetLastErrorName()` on every subsystem (Blueprint node **Get Last Error Name**) gives the server's fixed name for a failure, for example `steam_ticket_refused`. `GameFuseUtilities::SteamTicketToHex` (Blueprint node **Steam Ticket To Hex**) turns the ticket's bytes into the hex text the sign in takes. The plugin does not need the Steamworks SDK itself. The Steam session ticket is never written to the output log. See [Sign in with Steam](#sign-in-with-steam).
- **3.5.3:** Supports Unreal Engine 5.7, 5.8 and 5.9 (5.9 is new, 5.6 is dropped; 3.5.2 is the last version with a 5.6 download). Built with Unreal's `BuildPlugin` command on 5.7.4, 5.8.4 and 5.9.0. No code changes.
- **3.5.2:** The plugin packages cleanly with Unreal's `BuildPlugin` command (the build the Fab store runs): `GameFuseUtilities.cpp` now includes the JSON writer headers it uses.
- **3.5.1:** `LeaveGroup` works (it called the wrong address), reading a player's multiplayer game rounds no longer crashes the game, and `GetCredits()` is right straight after `PurchaseStoreItem` and `RemoveStoreItem`. Multiplayer on gamefuse.co: when a room ends, `OnClosed` gives the real reason (`ended`, `kicked`, `error`, `no_match`) and no longer `lost`.
- **3.5.0, fixes from building a test game on three engines:**
  - **Why a call failed:** `GetLastError()` and `GetLastErrorCode()` on every subsystem (`UGameFuseManager`, `UGameFuseUser`, `UGameFuseRounds`, `UGameFuseFriends`, `UGameFuseGroups`, `UGameFuseChat`; Blueprint nodes **Get Last Error** and **Get Last Error Code**) give the server's words for the last failed request, for example `Invalid email or password`, and its HTTP code. Read them inside the callback that got an empty result or `false`.
  - **Groups:** `JoinGroup` works (it now tells the server which player is joining). `FetchMyGroups` reads the answer of `GET /user/groups`.
  - **Leaderboards:** entries saved by the JavaScript and Unity libraries are no longer left out of `FetchLeaderboardEntries`. Their extra data is read whether it holds text, numbers or booleans (`"13069"`, `"true"`); extra data that cannot be read gives an empty map and the entry stays. `AddLeaderboardEntry` also takes a `TSharedPtr<FJsonObject>`, so C++ can save real numbers and booleans. Game round extra data is read the same way.
  - **Group chat:** `UGameFuseChat::CreateGroupChat(GroupId, InitialMessage, Callback)` (Blueprint node **Create Group Chat**) starts a group's chat. `FGFChat` has a `GroupId`. The Blueprint node **Create Chat** now calls its callback.
  - **Friends in one call:** after `FetchFriendshipData`, `GetFriendsList()`, `GetOutgoingRequests()` and `GetIncomingRequests()` hold all three lists (outgoing used to get a copy of incoming).
  - **Callbacks that take a lambda:** `MarkMessageAsRead(MessageId, FGFChatActionCallback::CreateLambda(...))`, and on a room `OnClosedNative`, `OnPlayersNative`, `OnReconnectingNative` and `OnReconnectedNative` next to `OnMessageNative`.
  - **The log:** the player's sign-in token is no longer written to the output log; only its first 4 characters are shown.
- **Realtime multiplayer for Unreal:** the `UGameFuseMultiplayer` subsystem and `UGameFuseRoom` cover matchmaking queues, private rooms with a 6-character code, messages both ways and reconnecting after a drop, from C++ or Blueprints. They use the engine's own `HTTP`, `WebSockets` and `Json` modules. See [Multiplayer](#multiplayer) below and the [Unreal C++ client docs](https://docs.gamefuse.co/Multiplayer/unreal%20c%2B%2B%20client/).
- **Game files:** `DownloadFile` on `UGameFuseManager` (Blueprint node **Download File**) downloads a file you uploaded in the Files tab of the dashboard, in memory or keeping a copy on the device that is only downloaded again when it changes. See [Game files](#game-files).
- **Catch errors:** one line, `UGameFuseManager::CatchErrors()` (Blueprint node **Catch Errors**), sends your game's logged errors, fatal errors and crashes to the Errors tab of the GameFuse dashboard. See [Catch errors](#catch-errors).
- **AI coding tools (MCP):** connect Claude Code, Cursor and others to your GameFuse games. See [AI coding tools (MCP)](#ai-coding-tools-mcp).
- **Docs:** everything is at https://docs.gamefuse.co.

## Getting Started
 - The first step of integrating GameFuse with your project, is to make an account in [Gamefuse.co](https://gamefuse.co/)
 - After creating your account, add your first game and note the ID and API Token.
 - With this setup, you can now connect via your game client.  
 - [Download](https://github.com/GameFuseCo/game-fuse-cpp) the plugin source and unzip it, or get it from the [Fab Store](https://www.fab.com/listings/b541509e-d123-4785-b26e-ac2a3ed89ea1). Add it to your Unreal project as `Plugins/GameFuse` and enable it inside the engine.
 - The plugin (3.7.0) supports Unreal Engine 5.7, 5.8 and 5.9. The [releases page](https://github.com/GameFuseCo/game-fuse-cpp/releases) has one zip for each version. The GitHub download is source code, so Unreal builds it when you open the project. You need Visual Studio (Windows) or Xcode (Mac) installed.
 - If you want to use it in C++, add `"GameFuse"` and `"Json"` to your `Project.Build.cs`.
 - Full docs: https://docs.gamefuse.co


##### Click on the following link to see an example of GameFuse implemented in Unreal Blueprints



[GameFuse Unreal Example](https://github.com/game-fuse/game-fuse-unreal-example)



 *  Copyright (c) 2023-11-06 GameFuse
 *  MIT License. See LICENSE.
 

## Sign in with Steam

Players of a Steam game can sign in to GameFuse with their Steam account: no email, no password. The first time, GameFuse makes their account; after that the same Steam account always gets the same GameFuse player, with the same score, credits, attributes and friends.

Before you start: open your game's page on the GameFuse dashboard and, in the **Steam Integration** tab, put in your **Steam App ID** and your **Steam Web API key**. The key must be a Steamworks **publisher** Web API key (Steamworks > Users & Permissions > Manage Groups), not the key of a personal Steam account. Valve's test App ID 480 does not work, because nobody outside Valve has its publisher key: test with your own App ID. Without the two settings the sign in fails with `steam_not_set_up`.

The plugin does not include or need the Steamworks SDK. Your game asks Steam for a session ticket, turns its bytes into hex text and hands that text to the plugin. GameFuse then checks the ticket with Steam.

C++ with the Steamworks SDK (your game's module needs `"Steamworks"` in its Build.cs, and Steam must be running):

```cpp
#include "Subsystems/GameFuseUser.h"
#include "Subsystems/GameFuseFriends.h"
#include "Library/GameFuseUtilities.h"
#include "steam/steam_api.h"

// Not a UCLASS: STEAM_CALLBACK does not go inside one. Keep one of these alive until GameFuse
// has answered (for example as a TSharedPtr member of your game instance).
class FSteamSignIn : public TSharedFromThis<FSteamSignIn>
{
public:
    explicit FSteamSignIn(UGameInstance* InGameInstance) : GameInstance(InGameInstance) {}
    ~FSteamSignIn() { CancelTicket(); }

    // 1. Ask Steam for a ticket. The text must be "gamefuse".
    //    False when Steam is not running or gave no ticket handle.
    bool Start()
    {
        if (SteamUser() == nullptr) { UE_LOG(LogTemp, Warning, TEXT("Steam is not running")); return false; }
        CancelTicket();
        TicketHandle = SteamUser()->GetAuthTicketForWebApi("gamefuse");
        if (TicketHandle == k_HAuthTicketInvalid) { UE_LOG(LogTemp, Warning, TEXT("Steam gave no ticket")); return false; }
        return true;
    }

private:
    // 2. Steam answers here (your game must call SteamAPI_RunCallbacks() every frame;
    //    Unreal's Steam plugins already do).
    STEAM_CALLBACK(FSteamSignIn, OnTicket, GetTicketForWebApiResponse_t);

    // 6. When GameFuse has answered, the ticket has done its work: give it back to Steam.
    void CancelTicket()
    {
        if (TicketHandle != k_HAuthTicketInvalid && SteamUser() != nullptr) {
            SteamUser()->CancelAuthTicket(TicketHandle);
        }
        TicketHandle = k_HAuthTicketInvalid;
    }

    TWeakObjectPtr<UGameInstance> GameInstance;
    HAuthTicket TicketHandle = k_HAuthTicketInvalid;
};

void FSteamSignIn::OnTicket(GetTicketForWebApiResponse_t* Response)
{
    if (TicketHandle == k_HAuthTicketInvalid || Response->m_hAuthTicket != TicketHandle) { return; }
    if (Response->m_eResult != k_EResultOK || !GameInstance.IsValid()) {
        UE_LOG(LogTemp, Warning, TEXT("Steam gave no ticket"));
        CancelTicket();
        return;
    }

    // 3. The ticket's bytes as hex text: m_cubTicket bytes of m_rgubTicket.
    const FString Ticket = GameFuseUtilities::SteamTicketToHex(Response->m_rgubTicket, Response->m_cubTicket);

    // 4. Sign in straight away (after SetUpGame has finished).
    UGameFuseUser* User = GameInstance->GetSubsystem<UGameFuseUser>();
    UGameFuseFriends* Friends = GameInstance->GetSubsystem<UGameFuseFriends>();
    TWeakPtr<FSteamSignIn> WeakThis = AsShared();
    User->SignInWithSteam(Ticket, FGFUserDataCallback::CreateLambda([WeakThis, User, Friends](bool bSuccess, const FGFUserData& Player)
    {
        // GameFuse has answered: cancel the ticket, whatever the answer.
        if (const TSharedPtr<FSteamSignIn> This = WeakThis.Pin()) { This->CancelTicket(); }

        if (!bSuccess) {
            // Words for the log, the HTTP code, and the server's fixed name to compare against
            UE_LOG(LogTemp, Warning, TEXT("%s (%d, %s)"), *User->GetLastError(), User->GetLastErrorCode(), *User->GetLastErrorName());
            return;
        }

        UE_LOG(LogTemp, Log, TEXT("Signed in as %s, Steam name %s, Steam ID %s"), *Player.Username, *Player.SteamName, *Player.SteamId);

        // 5. The player's Steam friends who also play this game.
        Friends->FetchSteamFriends(FGFSteamFriendsCallback::CreateLambda([Friends](bool bFetched, const TArray<FGFUserData>& SteamFriends, bool bPrivate)
        {
            if (!bFetched) { UE_LOG(LogTemp, Warning, TEXT("No Steam friends: %s"), *Friends->GetLastError()); return; }
            if (bPrivate) { UE_LOG(LogTemp, Log, TEXT("This player's Steam friends list is private")); return; }
            for (const FGFUserData& Friend : SteamFriends) {
                UE_LOG(LogTemp, Log, TEXT("%s (%s) score %d"), *Friend.SteamName, *Friend.Username, Friend.Score);
            }
        }));
    }));
}
```

Keep it as `TSharedPtr<FSteamSignIn> SteamSignIn = MakeShared<FSteamSignIn>(GetGameInstance());` and call `SteamSignIn->Start()`.

### The ticket

Ask Steam for a new ticket for each sign in and send it straight away; a ticket that is cancelled, expired, for another app or made with another text is refused (401). Check `SteamUser()` for null before you use it (it is null when Steam is not running or `SteamAPI_Init` failed) and check the handle that `GetAuthTicketForWebApi` returns against `k_HAuthTicketInvalid`. When GameFuse has answered, cancel the ticket: `SteamUser()->CancelAuthTicket(TicketHandle);`. Do not cancel it sooner: Steam refuses a cancelled ticket.

If you pass another text than `"gamefuse"` to `GetAuthTicketForWebApi`, pass the same text as the third argument: `SignInWithSteam(Ticket, Callback, TEXT("my-text"))`.

### After the sign in

After `SignInWithSteam` the plugin is signed in just as after `SignIn`: `IsSignedIn()` is true, the sign in is saved for the next start, and score, credits, attributes, leaderboards, friends, groups, chat and `UGameFuseMultiplayer::UseGameFuseUserToken()` all work.

- A Steam sign in does not replace the player's authentication token. A token from an earlier sign in, on this or another device, keeps working.
- `GetCurrentUserData()` has `SteamId` (the 64-bit Steam ID as text), `SteamName` and `SteamAvatarUrl`. They are in the saved sign in too, so at the next start the restored player is still known as a Steam player.
- `SteamId` is only filled for the signed-in player and for Steam friends (`FetchSteamFriends`). Every other player the plugin gives you (friends, group members, chat participants, fetched users, leaderboard players) has `SteamName` and `SteamAvatarUrl` when they have a Steam account, and an empty `SteamId`.
- `UGameFuseUser::IsSteamUser(UserData)` (also `GameFuseUtilities::IsSteamUser`) is true when `SteamId` or `SteamName` is not empty, so it works for both.
- A player made by a Steam sign in has no email: `email` in the server's answer is an empty text (`FGFUserData` has no email field; you see it in the Blueprint callback's response text).

### Players who already have an email account

`SignInWithSteam` makes a new GameFuse player for a Steam account it has not seen. To move an existing email player to Steam, sign them in by email once, then link:

```cpp
// The player is signed in (SignIn by email, or a saved sign in). Ticket: a new Steam ticket, got as above.
User->LinkSteam(Ticket, FGFUserDataCallback::CreateLambda([User](bool bSuccess, const FGFUserData& Player)
{
    // (cancel the Steam ticket here too)
    if (!bSuccess) {
        if (User->GetLastErrorName() == TEXT("steam_already_linked")) { /* that Steam account belongs to another player of this game */ }
        else if (User->GetLastErrorName() == TEXT("player_already_linked")) { /* this player has another Steam account */ }
        return;
    }
    UE_LOG(LogTemp, Log, TEXT("%s is now linked to Steam account %s"), *Player.Username, *Player.SteamId);
}));
```

From then on `SignInWithSteam` with that Steam account signs this same player in. On success the current user data and the saved sign in get the Steam fields. The callback always runs; it gets `false` at once when nobody is signed in. `LinkSteam` takes the same optional third argument as `SignInWithSteam`.

### Steam friends

`FetchSteamFriends(Callback, bForce = false)` calls back with `(bSuccess, SteamFriends, bPrivate)`:

- `bSuccess` is false when the request failed, when the answer could not be read, and when nobody is signed in (the callback then runs at once). `GetLastError()`, `GetLastErrorCode()` and `GetLastErrorName()` on the Friends subsystem say why.
- `bPrivate` is true when the player's Steam friends list is private: Steam gives nothing, so the list is empty.
- The list is also empty, with `bSuccess` true, when Steam friends are not there for this player. `GetSteamFriendsUnavailableReason()` then says why: `not_steam_player` (the player has no Steam account: sign in with Steam or link one) or `steam_not_set_up` (the game has no Steam settings on the dashboard). It is empty when Steam friends could be read.
- After a success, `GetSteamFriendsList()`, `IsSteamFriendsListPrivate()` and `GetSteamFriendsUnavailableReason()` hold the same.

The plugin keeps the last answer for 60 seconds. A call in that time runs the callback at once with the kept answer and sends nothing (the returned request ID is then not valid). Pass `bForce` as true to ask the server anyway. A call made while a fetch is under way never sends a second request: it waits for the answer of the first. The kept answer is dropped when a player signs in, on `LogOut` and after `LinkSteam`. The server gives at most 200 friends, allows 12 fetches a minute for each player (429 after that) and itself keeps Steam's answer for 5 minutes, so a new Steam friend can take that long to show up, with `bForce` too.

Steam friends are apart from GameFuse friends (`FetchMyFriendsList`): nobody has to send or accept a request.

### When it fails

`GetLastError()` has the server's words (for a log or a message), `GetLastErrorCode()` the HTTP code and `GetLastErrorName()` the server's fixed name for the failure. The words may change; compare against the name.

| Code | Name | Why |
| --- | --- | --- |
| 404 | `game_not_found` | the game id or API token is wrong |
| 402 | `game_disabled` | the game is disabled |
| 422 | `steam_not_set_up` | the Steam App ID and Steam Web API key are not in the game's Steam Integration tab |
| 422 | `steam_bad_ticket_format` | the ticket is not hex text |
| 422 | `steam_bad_identity` | the third argument (the text passed to `GetAuthTicketForWebApi`) is not usable |
| 422 | `steam_key_refused` | Steam refused the game's Web API key: it must be a Steamworks publisher key for this App ID |
| 401 | `steam_ticket_refused` | Steam refused the ticket: cancelled, expired, for another app, or made with another text than the one passed |
| 401 | `steam_ticket_reused` | GameFuse has had this ticket already: ask Steam for a new one |
| 409 | `steam_already_linked` | `LinkSteam`: that Steam account belongs to another player of this game |
| 409 | `player_already_linked` | `LinkSteam`: this player has another Steam account |
| 503 | `steam_busy`, `steam_unavailable` | GameFuse could not ask Steam just now; try again later (the answer has a `Retry-After` header) |
| 429 | (none) | too many tries; wait and try again. The answer is plain text, so there is no name |
| 0 | (none) | no answer from the server, or nothing was sent because nobody is signed in |

### Blueprints

On the GameFuse User subsystem: **Sign In With Steam** and **Link Steam Account** (Ticket, Identity, Callback; leave Identity empty), **Steam Ticket To Hex** (an array of bytes to the hex text), **Is Steam User** (a user data struct to true or false) and **Get Last Error Name**. On the GameFuse Friends subsystem: **Fetch Steam Friends** (Callback, Force), then **Get Steam Friends List**, **Is Steam Friends List Private** and **Get Steam Friends Unavailable Reason**. The callbacks of **Fetch Steam Friends** and **Link Steam Account** always run, with Success false when nobody is signed in. The Steam fields are on the user data struct as **Steam Id**, **Steam Name** and **Steam Avatar Url**. Blueprints have no node of their own for getting the ticket from Steam: get it in C++ as above, or from a Steam plugin that gives you the ticket of `GetAuthTicketForWebApi` (and cancel it there when GameFuse has answered).

## Catch errors

Send your game's errors and crashes to the **Errors** tab of your game on the GameFuse dashboard, where they are grouped, graphed and searchable, and you get an email about new errors and bursts. Docs: https://docs.gamefuse.co/Errors/overview/

C++, once at start (it may come before `SetUpGame` finishes; events wait until the game id and token are known):

```cpp
#include "Subsystems/GameFuseManager.h"

UGameFuseManager::CatchErrors();                       // or CatchErrors(TEXT("1.0.3"), /*bCaptureLoggedErrors*/ false)

// Send one yourself (works without CatchErrors, needs SetUpGame):
UGameFuseManager::SendError(TEXT("Save file was empty"), {{TEXT("slot"), TEXT("2")}});
UGameFuseManager::SendError(TEXT("Shop did not load"), {});
```

Blueprints: call **Catch Errors** (GameFuse | Errors) in your Game Instance's Init or the first level's BeginPlay, and **Send Error** with a message and an optional map of details.

What is caught:

- lines logged with `Error` verbosity (`UE_LOG(..., Error, ...)`, failed ensures), as level `error` with the log category as the type; turn off with `bCaptureLoggedErrors = false`;
- fatal errors and crashes, as level `crash` with the error text and call stack, written to disk while the game is dying and sent on the next start;
- on desktop builds (not in the editor), a game that did not close cleanly last time (killed, hung, power loss): one `crash` event, "The game closed unexpectedly last time".

Every event carries the platform (`unreal`), the plugin version, your release (the `Release` you pass, or Project Settings > Description > Project Version), the OS, the CPU, the signed-in GameFuse player's id and the current map. Events are saved first to `Saved/GameFuse/PendingErrors.json` (at most 50), then sent in batches about 2 seconds later; what is left when the game closes or crashes is sent on the next start. At most 30 events a minute are sent, and the same error at most 5 times a minute. If the server is busy or unreachable the events stay saved for later. The catcher never reports errors caused by sending errors, and swallows its own failures.

## Game files

Game files are big files your game downloads while it runs (map backgrounds, music, models), kept outside the build. You upload them in the **Files** tab of your game on the GameFuse dashboard or with `gamefuse files upload`; a game can only download them. They are not public: each download sends your game's **file key** (`gfk_...`). `SetUpGame` gets the files address and the file key for you, so call it first. Docs: https://docs.gamefuse.co/Game%20Files/loading%20files%20in%20your%20game/

C++, in memory (nothing is written to the device):

```cpp
#include "Subsystems/GameFuseManager.h"
#include "ImageUtils.h"

void AMapLoader::LoadBackground(const FString& MapName)
{
    UGameFuseManager* GameFuse = GetGameInstance()->GetSubsystem<UGameFuseManager>();
    GameFuse->DownloadFile(TEXT("maps/") + MapName + TEXT(".png"), /*bSaveToDevice*/ false,
        FGFFileCallback::CreateWeakLambda(this, [this](const FGFFileResult& Result)
        {
            if (!Result.bSuccess) { UE_LOG(LogTemp, Warning, TEXT("%s"), *Result.Error); return; }
            ShowBackground(FImageUtils::ImportBufferAsTexture2D(Result.Bytes)); // PNG or JPEG bytes into a UTexture2D
        }));
}
```

C++, keeping a copy on the device:

```cpp
GameFuse->DownloadFile(TEXT("music/theme.ogg"), /*bSaveToDevice*/ true,
    FGFFileCallback::CreateWeakLambda(this, [this](const FGFFileResult& Result)
    {
        if (!Result.bSuccess) { UE_LOG(LogTemp, Warning, TEXT("%s"), *Result.Error); return; }
        // Result.Bytes      the file
        // Result.LocalPath  full path of the copy: <ProjectSavedDir>/GameFuse/Files/<game id>/music/theme.ogg
        // Result.bFromDevice true when the copy was used instead of downloading again
    }));

GameFuse->IsFileOnDevice(TEXT("music/theme.ogg"));       // is there a copy?
GameFuse->DeleteFileFromDevice(TEXT("music/theme.ogg")); // delete one copy
GameFuse->ClearFilesOnDevice();                          // delete every copy for this game
```

With `bSaveToDevice` the next call asks the server whether the file changed. If it did not, nothing is downloaded and the copy comes back with `bFromDevice` true; if it did, the copy is replaced. The copy is also returned when the server cannot be reached or is busy, so files a player already has keep working offline. A file that was deleted from the Files tab is deleted from the device on the next call.

`FGFFileResult` has `bSuccess`, `Path`, `Bytes`, `LocalPath`, `bFromDevice`, `Error` (what went wrong, in words) and `Status` (the HTTP status, 0 for none). Errors you may see: no file at that path (404), the file was taken offline (410), too many downloads from one internet address (429, with how long to wait), the file key was refused (401; the plugin first asks for the key again once, in case you made a new one), and calling before `SetUpGame` finished. Paths look like `maps/forest.png`; a path with `..`, a backslash, a slash at the start or end or an empty part is refused.

`GetFileUrl(TEXT("video/intro.mp4"))` gives the full address with `?key=<file key>` on the end, for things that load from an address themselves (a media player, a web view).

Blueprints (GameFuse | Files, on the GameFuse Manager subsystem):

- **Download File** (Path, Save To Device, Callback): the callback's Result has Bytes, Local Path, From Device, Success and Error.
- **Is File On Device**, **Delete File From Device**, **Clear Files On Device**, **Get File Url**.
- To show a picture, pass Result's Bytes to the engine's **Import Buffer as Texture 2D** node, or with Save To Device on pass Local Path to **Import File as Texture 2D**.

## Multiplayer

GameFuse Multiplayer gives your game realtime rooms: matchmaking queues, private rooms with a 6-character code, messages between players, and automatic reconnection after a dropped connection. The game logic runs in **room code**, one JavaScript file you upload to GameFuse; the plugin is the client. It speaks the same protocol to the same host as the GameFuse browser client (the host is built on Colyseus 0.16).

Docs:
- [Overview](https://docs.gamefuse.co/Multiplayer/overview/)
- [Quick start](https://docs.gamefuse.co/Multiplayer/quick%20start/)
- [Unreal C++ client reference](https://docs.gamefuse.co/Multiplayer/unreal%20c%2B%2B%20client/)
- [Room code reference](https://docs.gamefuse.co/Multiplayer/room%20code%20reference/)
- [Connection drops and rejoining](https://docs.gamefuse.co/Multiplayer/connection%20drops%20and%20rejoining/)

### Setup

1. Turn on Multiplayer for your game on its Multiplayer tab in the GameFuse dashboard.
2. Write and upload room code with the `gamefuse` CLI:
   ```sh
   npm i -g gamefuse
   gamefuse multiplayer init      # makes a starter room code file
   gamefuse multiplayer deploy    # uploads it (deploy --mode superpong for another game mode)
   ```
3. In Unreal, enable the GameFuse plugin. The multiplayer client uses the engine's `WebSockets` and `HTTP` modules (the plugin's Build.cs already depends on them). In C++, add `"GameFuse"` and `"Json"` to your module's Build.cs dependencies.

Everything is on the `UGameFuseMultiplayer` game instance subsystem. It uses the game id and token from `UGameFuseManager::SetUpGame` (or call `SetGame(Id, Token)`). Rooms are `UGameFuseRoom` objects. All callbacks and events fire on the game thread.

### C++

```cpp
#include "Subsystems/GameFuseMultiplayer.h"
#include "Objects/GameFuseRoom.h"

UGameFuseMultiplayer* Multiplayer = GetGameInstance()->GetSubsystem<UGameFuseMultiplayer>();

// 1. Sign in: as a guest (saved and reused on later runs), or as the player signed in with UGameFuseUser.
Multiplayer->SignInAsGuest(FGFMultiplayerCallback::CreateLambda([this, Multiplayer](bool bSuccess, const FGFMultiplayerError& Error) {
	if (!bSuccess) { UE_LOG(LogTemp, Error, TEXT("%s"), *Error.Message); return; }

	// 2. Join a queue (or CreateRoom / JoinRoom(Code, ...)).
	TSharedPtr<FJsonObject> Options = MakeShared<FJsonObject>();
	Options->SetStringField(TEXT("clientVersion"), TEXT("1"));
	Multiplayer->JoinQueue(TEXT("1v1"), Options, FGFMultiplayerJoinCallback::CreateLambda(
		[this](bool bJoined, UGameFuseRoom* Room, const FGFMultiplayerError& JoinError) {
			if (!bJoined) { UE_LOG(LogTemp, Error, TEXT("%s (%s)"), *JoinError.Message, *JoinError.Code); return; }

			UE_LOG(LogTemp, Log, TEXT("In room %s as seat %d"), *Room->GetCode(), Room->GetMe().Seat);

			// 3. Events. Messages that arrive before you bind are kept and delivered when you do.
			Room->OnMessageNative.AddLambda([](const FString& Type, const TSharedPtr<FJsonValue>& Data) {
				UE_LOG(LogTemp, Log, TEXT("message %s"), *Type);
			});
			Room->OnClosedNative.AddWeakLambda(this, [](const FString& Reason, const FString& Detail) {
				UE_LOG(LogTemp, Log, TEXT("room closed: %s"), *Reason);
			});
			// or, with a UFUNCTION(const FString& Reason, const FString& Detail):
			// Room->OnClosed.AddDynamic(this, &AMyActor::HandleRoomClosed);

			// 4. Send messages to your room code's message(room, player, type, data).
			TSharedPtr<FJsonObject> Move = MakeShared<FJsonObject>();
			Move->SetNumberField(TEXT("x"), 1);
			Room->SendObject(TEXT("move"), Move);
		}));
}));

// Or: Multiplayer->UseGameFuseUserToken();   // after UGameFuseUser::SignIn
// Or: Multiplayer->UseToken(AuthenticationToken);
// Private rooms: Multiplayer->CreateRoom(TEXT(""), Options, Callback);  (or CreateRoom(TEXT("superpong"), ...) for a game mode)
//                Multiplayer->JoinRoom(TEXT("K7M2QX"), Options, Callback);
// Stop waiting:  Multiplayer->LeaveQueue();   (a waiting JoinQueue fails with Error.Code "cancelled")
// After a crash/restart: Multiplayer->Resume(Callback);   (no room and an empty Error = nothing to resume)
// Leave:         Room->Leave();
```

### Blueprints

Get the **GameFuse Multiplayer** subsystem from the game instance, then:

- **Sign In As Guest**, **Use GameFuse User Token** or **Use Token**
- **Join Queue** (Queue, Options JSON), **Create Room** (Game Mode, Options JSON), **Join Room** (Code, Options JSON), **Resume**, **Leave Queue**. Options JSON is a JSON object as text, for example `{"clientVersion":"1"}`, or empty. Each join node has a callback with `bSuccess`, the `Room`, and an `Error` (Message, Code, Status).
- On the room: bind **On Message** (Type, Data JSON), **On Players**, **On Reconnecting**, **On Reconnected**, **On Closed** (Reason, Detail). Call **Send (JSON)** (Type, Data JSON), **Leave**, and read **Get Code**, **Get Me**, **Get Players**, **Is Reconnecting**, **Is Closed**.
- Settings: **Set Api Url** (only for a GameFuse other than gamefuse.co), **Set Game**, **Set Auto Reconnect**, **Set Client Version**.

### Events

| Event | Arguments | When |
| --- | --- | --- |
| `OnMessage` / `OnMessageNative` | type, data (JSON text / `FJsonValue`) | room code sent this player a message |
| `OnPlayers` / `OnPlayersNative` | `TArray<FGFMultiplayerPlayer>` (Id, Name, Seat, bConnected) | the player list changed |
| `OnReconnecting` / `OnReconnectingNative` | | this player's connection dropped; the plugin is retrying (after 0.5, 1, 2, 3, 4, 5... s, for as long as the room holds the seat) |
| `OnReconnected` / `OnReconnectedNative` | | back in; messages flow again |
| `OnClosed` / `OnClosedNative` | reason, detail | `left` (you called Leave), `ended` (room code ended the game), `kicked`, `lost` (could not get back in time), `error` (the host closed the room), `no_match` (nobody else joined a queue in time) |

The plain names (`OnClosed`...) are for Blueprints and `AddDynamic` with a `UFUNCTION`; the `...Native` twins fire at the same moments and take a lambda (`AddLambda`, `AddWeakLambda`, `AddUObject`).

Join errors carry `Error.Code` `no_match`, `rejected`, `cancelled` or `busy` from matchmaking. Messages are limited to 4 KB and 60 a second per player. The guest token and the room to resume are saved in `GameUserSettings.ini` under `[GameFuse.Multiplayer]`.

Long matchmaking waits (room code with `findRoom`) keep the join request open; if your project lowers the engine's HTTP timeouts (`[HTTP]` in `DefaultEngine.ini`), keep them longer than your `matchmaking.waitSeconds`.

### AI coding tools (MCP)

GameFuse has an MCP server for AI coding tools (Claude Code, Cursor and others) that help you write room code and client code. See:

- [MCP server](https://docs.gamefuse.co/Multiplayer/mcp%20server/)
- [For AI coding agents](https://docs.gamefuse.co/Multiplayer/for%20ai%20coding%20agents/)

For Claude Code (use your own `gfmcp_` key from the dashboard):

```sh
claude mcp add --transport http gamefuse https://gamefuse.co/mcp --header "Authorization: Bearer gfmcp_..."
```

### How it is built, and running the tests

- The core is in `Source/GameFuse/Private/Multiplayer/Core/GFP2P*`, plain C++17 like the rest of the multiplayer core: the client (asks GameFuse for the game's setup, then joins), the session (who is host, the frames between players, the shared state and its merge patch, the events) and the relay link (built on the room-code client; it sends every frame through a room on the multiplayer server). `UGameFuseP2PMultiplayer` and `UGameFuseP2PSession` expose the core to C++ and Blueprints.
- The standalone tests (`Tests/Standalone/run_tests.sh`, names starting `p2p`) run the core against the GameFuse multiplayer test stack (the real multiplayer host and a fake GameFuse API): joining a queue, a private room by its code, messages, the shared state, a host that leaves or vanishes, `Lock`, `Kick`, `End` with results and `Leave`. They need `node` and a checkout of `game-fuse-rails` next to this repo, or `GAMEFUSE_MULTIPLAYER_DIR` pointing at its `multiplayer` folder.
- `Tests/Interop/run_unreal_p2p_tests.sh` (Mac) runs the automation tests `GameFuse.P2P.TwoSessions` and `GameFuse.P2P.Interop` inside the editor: a match between two Unreal sessions, and a match between an Unreal session and a GameFuse JavaScript SDK player in Node, once with each as the host. It needs `node`, a checkout of `game-fuse-rails` and one of `game-fuse-js` next to this repo, or `GAMEFUSE_MULTIPLAYER_DIR` and `GAMEFUSE_JS_DIR` pointing at them.
- **What was run:** the standalone tests on a Mac, and those automation tests on a Mac (Apple silicon) with Unreal Engine 5.9. Windows, Linux, iOS and Android, and Unreal Engine 5.7 and 5.8, use the same code; the automation tests have not been run on them.

## License

MIT. Use it, change it, ship it, sell games with it; no permission needed. See [LICENSE](LICENSE). It comes as-is: GameFuse keeps it working with current engine versions as best it can, but a copy you download may fall behind newer engines or service changes over time.
