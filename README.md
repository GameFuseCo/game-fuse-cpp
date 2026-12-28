# Welcome to GameFuse

Use GameFuse in your UnrealEngine project to easily add authenticaion, user data, leaderboards, in game stores, realtime multiplayer (rooms that run on the GameFuse multiplayer server) and P2P Multiplayer (GameFuse matches the players and they send game data straight to each other) and more all without writing and hosting any servers, or writing any API code. Its never been easier to store your data online! GameFuse is always free for hobby and small indie projects. With larger usage there are metered usage fees.

## What's new

- **3.6.1, fixes from a P2P Multiplayer beta test:**
  - The plugin loads on every supported engine version without a question. `GameFuse.uplugin` no longer names one engine version (`EngineVersion`): with it, any other engine version asked "load anyway?", and a run with nobody there to answer started the game without the plugin and without an error. (`Scripts/build_plugin.py` still writes the engine version into each release zip.)
  - `UGameFuseP2PMultiplayer::GetAuthenticationToken()` (Blueprint node **Get Authentication Token**) gives the token of the player the P2P subsystem plays as, a guest's too, so a game can call the GameFuse API as that player (for example to read a leaderboard as a guest). `IsGuest()` (Blueprint node **Is Guest**) tells whether that player is a guest.
  - `UGameFuseP2PSession::OnConnectFailed` / `OnConnectFailedNative`: the host's game is told when a player was matched but could not connect to it (a strict NAT or a VPN can block direct connections). It fires on the host only, once for a player who has been in the room for 20 seconds without their connection opening, and again only if they connected later and then got stuck again. See [Events](#events).
- **3.6.0, P2P Multiplayer:** the new `UGameFuseP2PMultiplayer` subsystem and `UGameFuseP2PSession`, for C++ and Blueprints. GameFuse matches the players and makes the game round, the players send game data straight to each other, and one player's game is the host. No room code to upload and no multiplayer server to pay for. Direct connections use the WebRTC library that comes with Unreal Engine, so there is nothing extra to install. A match can mix Unreal, Unity and browser players. See [P2P Multiplayer](#p2p-multiplayer) below.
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
 - The plugin (3.6.1) supports Unreal Engine 5.7, 5.8 and 5.9. The [releases page](https://github.com/GameFuseCo/game-fuse-cpp/releases) has one zip for each version. The GitHub download is source code, so Unreal builds it when you open the project. You need Visual Studio (Windows) or Xcode (Mac) installed.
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

- `Source/GameFuse/Private/Multiplayer/Core/` is plain C++17 with no Unreal includes: msgpack, the Colyseus 0.16 frames, JSON, the room state machine (hello / players / messages / bye, close codes, reconnect retry schedule and give-up timing, keeping early messages) and the join / reconnect / resume flow, written against small interfaces for HTTP, WebSocket, timers and storage.
- `Source/GameFuse/Private/Multiplayer/GameFuseMultiplayerPlatform.cpp` implements those interfaces with `FHttpModule`, `FWebSocketsModule`, `FTSTicker` and `GConfig`; `UGameFuseMultiplayer` and `UGameFuseRoom` expose them to C++ and Blueprints.
- `Tests/Standalone/` compiles the same core with `clang++ -std=c++17` (no exceptions, no RTTI, warnings as errors, like an Unreal module) and tests it with plain POSIX sockets: unit tests for msgpack, frames, JSON and the state machine (with a fake clock), and integration tests against a local GameFuse test stack (a fake GameFuse API plus the real multiplayer host).

Run the standalone tests (macOS or Linux; needs `clang++`, and for the integration tests `node` and a checkout of `game-fuse-rails` next to this repo, or `GAMEFUSE_MULTIPLAYER_DIR` pointing at its `multiplayer` folder):

```sh
Tests/Standalone/run_tests.sh           # everything (starts and stops the test stack on ports 3193 / 2693)
Tests/Standalone/run_tests.sh --unit    # unit tests only, no node needed
```

The error catcher is built the same way: `Source/GameFuse/Private/Errors/Core/` is plain C++17 (the saved queue, flood limits, request bodies and what each server answer does) and is covered by the same standalone unit tests (`errors: ...`); `Source/GameFuse/Private/Errors/GameFuseErrorCatcher.cpp` hooks it into `GLog`, the crash handler, `FTSTicker` and `FHttpModule`.

Game files are built the same way too: `Source/GameFuse/Private/Files/Core/` is plain C++17 (which paths are allowed, the download address, the copies on the device with their etags, and what each server answer does), covered by the standalone unit tests named `files: ...`; `Source/GameFuse/Private/Files/GameFuseFilesPlatform.cpp` gives it `FHttpModule` and `IFileManager`.

There are also Unreal automation tests for the core (`GameFuse.Multiplayer.Core.*` in the Session Frontend). The core the Unreal layer wraps is the code the standalone tests cover.

## P2P Multiplayer

With P2P Multiplayer, GameFuse matches the players and makes the game round, and the players then send game data straight to each other. One player's game is the **host**: it holds the shared state, and every other player talks only to the host. There is no room code to upload and no multiplayer server runs the match, so there is no multiplayer server to pay for. If the host leaves or drops, another player becomes the host and the match goes on.

GameFuse is only called to get the players together. Once every player is connected and the room is locked (a room that fills is locked; the host can also call `Lock`), no player's game calls GameFuse again until a connection drops or the host calls `End`. On the P2P setup the only thing counted against your plan is matchmaking: each `JoinQueue`, `CreateRoom` or `JoinRoom` that puts a player in a seat. Messages, state changes and the number of players are not counted.

It works from C++ and from Blueprints, and players on Unreal, Unity and the browser (the GameFuse JavaScript library) can be in the same match. Docs pages: [C++](https://docs.gamefuse.co/C%2B%2B%20Unreal%20Engine/p2p%20multiplayer/), [Blueprints](https://docs.gamefuse.co/Blueprints%20Unreal/p2p%20multiplayer/).

### Setup

1. On your game's **Multiplayer** tab in the GameFuse dashboard, choose **P2P**. If your players' networks block direct connections, choose **relay** instead: every message then goes through the GameFuse multiplayer server, which only passes it on. The game code is the same for both, and you can switch at any time.
2. In Unreal, enable the GameFuse plugin. There is nothing else to install: direct connections use the WebRTC library that comes with Unreal Engine (data channels only, no audio or video). In C++, add `"GameFuse"` and `"Json"` to your module's Build.cs dependencies.

Everything is on the `UGameFuseP2PMultiplayer` game instance subsystem. It uses the game id and token from `UGameFuseManager::SetUpGame` (or call `SetGame(Id, Token)`). A match you are in is a `UGameFuseP2PSession`. All callbacks and events fire on the game thread.

Unreal Engine has WebRTC for Windows, Mac, Linux (x64), iOS and Android. On any other platform the P2P setup fails to join with `Error.Code` `no_direct`, and the relay setup works; `UGameFuseP2PMultiplayer::IsDirectSupported()` (Blueprint node **Is Direct Supported**) tells you which you have.

### C++

```cpp
#include "Subsystems/GameFuseP2PMultiplayer.h"
#include "Objects/GameFuseP2PSession.h"

UGameFuseP2PMultiplayer* P2P = GetGameInstance()->GetSubsystem<UGameFuseP2PMultiplayer>();

// 1. Sign in: as a guest (saved and reused on later runs), or as the player signed in with UGameFuseUser.
P2P->SignInAsGuest(FGFMultiplayerCallback::CreateLambda([this, P2P](bool bSuccess, const FGFMultiplayerError& Error) {
	if (!bSuccess) { UE_LOG(LogTemp, Error, TEXT("%s"), *Error.Message); return; }

	// 2. Join a queue (or CreateRoom / JoinRoom(Code, ...)). The session comes back at once,
	//    also when nobody else is there yet: OnPlayers tells when someone joins.
	FGFP2PJoinOptions Options;
	Options.MaxPlayers = 2;
	Options.ClientVersion = TEXT("1");
	Options.OptionsJson = TEXT("{\"skin\":\"red\"}");   // what the other players see on this player
	P2P->JoinQueue(TEXT("1v1"), Options, FGFP2PJoinCallback::CreateLambda(
		[this](bool bJoined, UGameFuseP2PSession* Session, const FGFMultiplayerError& JoinError) {
			if (!bJoined) { UE_LOG(LogTemp, Error, TEXT("%s (%s)"), *JoinError.Message, *JoinError.Code); return; }

			UE_LOG(LogTemp, Log, TEXT("In room %s, %s"), *Session->GetCode(), Session->IsHost() ? TEXT("I am the host") : TEXT("I am a client"));

			// 3. Events. What arrives before you bind is kept and delivered when you do.
			Session->OnMessageNative.AddWeakLambda(this, [Session](const FString& Type, const TSharedPtr<FJsonValue>& Data, const FGFP2PPlayer& From) {
				// The host decides what happens and puts it in the shared state.
				if (Session->IsHost() && Type == TEXT("score")) {
					TSharedPtr<FJsonObject> Patch = MakeShared<FJsonObject>();
					Patch->SetNumberField(FString::Printf(TEXT("score%d"), From.Seat), Data->AsNumber());
					Session->UpdateState(Patch);      // only the keys that change
				}
			});
			Session->OnStateNative.AddWeakLambda(this, [](const TSharedPtr<FJsonObject>& State, const TSharedPtr<FJsonObject>& Patch) {
				// Every player gets this after every change, the host too. Draw the game from State.
			});
			Session->OnHostNative.AddWeakLambda(this, [](const FGFP2PPlayer& Host, bool bIsMe) {
				// When the host is first known and whenever it changes. bIsMe: this game is the host now.
			});
			Session->OnClosedNative.AddWeakLambda(this, [](const FString& Reason, const FString& Detail) {
				UE_LOG(LogTemp, Log, TEXT("session closed: %s"), *Reason);
			});
			// or, with a UFUNCTION(const FString& Reason, const FString& Detail):
			// Session->OnClosed.AddDynamic(this, &AMyActor::HandleSessionClosed);

			// 4. Messages: to the host, to one player, or to everyone else.
			Session->Send(TEXT("score"), MakeShared<FJsonValueNumber>(3));
			// Session->SendTo(PlayerId, TEXT("hi"), nullptr);
			// Session->Broadcast(TEXT("emote"), MakeShared<FJsonValueString>(TEXT("wave")));
		}));
}));

// Or: P2P->UseGameFuseUserToken();   // after UGameFuseUser::SignIn
// Or: P2P->UseToken(AuthenticationToken);
// The player's token, to call the GameFuse API as them (a guest too): P2P->GetAuthenticationToken();   P2P->IsGuest();
// Private rooms: P2P->CreateRoom(Options, Callback);   then share Session->GetCode()
//                P2P->JoinRoom(TEXT("K7M2QX"), Options, Callback);
// Stop waiting:  P2P->LeaveQueue();   (a session nobody else joined closes with "left")
// Host only:     Session->SetState(State); Session->UpdateState(Patch); Session->Lock(); Session->Kick(PlayerId, TEXT("why"));
//                Session->End(Results, TEXT(""));   // saves the results to the game round and closes the session for everyone
// Leave:         Session->Leave();
```

Ending a match with results (host only):

```cpp
TArray<FGFP2PResult> Results;
for (const FGFP2PPlayer& Player : Session->GetPlayers()) {
	FGFP2PResult Result;
	Result.UserId = Player.Id;
	Result.Score = 10;      // set bHasScore = false to save no score
	Result.Place = 1;       // 0 = not given
	Results.Add(Result);
}
Session->OnEndFailedNative.AddWeakLambda(this, [](const FString& Error) {
	// GameFuse did not save the results. Nobody was told the match ended: show Error, then call End again.
});
Session->End(Results, TEXT("{\"map\":\"forest\"}"));   // when GameFuse has saved them, every session closes with "ended"
```

`End` asks GameFuse first and tells the players only after GameFuse has answered. It returns true when the call is on its way. If GameFuse cannot be reached (three tries) or refuses the results, `OnEndFailed` fires with the reason, `GetLastError()` holds it too, and the session stays open for everyone.

### Blueprints

Get the **GameFuse P2P Multiplayer** subsystem from the game instance, then:

- **Sign In As Guest**, **Use GameFuse User Token** or **Use Token**. **Is Signed In**, **Get Authentication Token** (the player's token, a guest's too, for calling the GameFuse API as that player) and **Is Guest**.
- **Join Queue** (Queue, Options), **Create Room** (Options), **Join Room** (Code, Options), **Leave Queue**, **Get Open Sessions**. Options is a **GF P2P Join Options** struct: Max Players, Client Version and Options Json (this player's options as JSON text, for example `{"skin":"red"}`, or empty). Each join node has a callback with `bSuccess`, the `Session`, and an `Error` (Message, Code, Status).
- On the session, bind **On Players**, **On Host** (Host, Is Me), **On Message** (Type, Data Json, From), **On State** (State Json, Patch Json), **On Round**, **On Reconnecting**, **On Reconnected**, **On Closed** (Reason, Detail), and on the host **On End Failed** (Error) and **On Connect Failed** (Player).
- On the session, call **Send (JSON)** (Type, Data Json), **Send To (JSON)** (Player Id, Type, Data Json), **Broadcast (JSON)** (Type, Data Json) and **Leave**. On the host also **Set State (JSON)**, **Update State (JSON)**, **Lock**, **Kick** (Player Id, Reason) and **End** (Results, Metadata Json).
- On the session, read **Get Code**, **Get Transport**, **Get Me**, **Get Players**, **Get Host**, **Is Host**, **Get State (JSON)**, **Get Round**, **Is Reconnecting**, **Is Closed**, **Get Last Error**.
- Settings: **Set Client Version**, **Set No Match Seconds**, **Set Ice Servers**, **Is Direct Supported**, **Set Game**, **Set Api Url** (only for a GameFuse other than gamefuse.co).

Data crosses into Blueprints as JSON text, the same way as on `UGameFuseRoom`: `{"x":1}`, `[1,2]`, `"hi"`, `3`, `true` or empty for nothing. A node that sends or changes something returns false when it could not, and **Get Last Error** says why in words.

### The session

| Member (C++ / Blueprint node) | What it is |
| --- | --- |
| `GetCode()` / **Get Code** | the room's 6-character code; share it so friends can `JoinRoom` |
| `GetTransport()` / **Get Transport** | `direct` (players connected to each other) or `relay` (through the GameFuse multiplayer server) |
| `GetMe()`, `GetPlayers()`, `GetHost()` | `FGFP2PPlayer`: `Id` (the GameFuse user id), `Name`, `Seat`, `bConnected`, `OptionsJson` (and `Options` in C++). Every player's options are in the list, on the P2P setup and on the relay setup |
| `IsHost()` / **Is Host** | whether this player's game is the host |
| `GetState()` / **Get State (JSON)** | the shared state: a JSON object. Read it anywhere; only the host changes it. It is converted once for each change, and `GetState()` hands out the same object until the next change, so read it and do not change it |
| `GetRound()` / **Get Round** | `FGFP2PRound`: `bHasRound`, `MultiplayerGameRoundId`, `GameRoundIds` (player id to game round id). GameFuse makes the round when the second player joins |
| `Send(Type, Data)` / **Send (JSON)** | a message to the host (on the host: delivered to itself) |
| `SendTo(PlayerId, Type, Data)` / **Send To (JSON)** | a message to one player |
| `Broadcast(Type, Data)` / **Broadcast (JSON)** | a message to everyone else |
| `SetState(State)` / **Set State (JSON)** | host only: replaces the whole state |
| `UpdateState(Patch)` / **Update State (JSON)** | host only: changes part of it. The patch holds only the keys to change: objects merge key by key, `null` removes a key, anything else (lists too) replaces |
| `Lock()` / **Lock** | host only: nobody else may join. With everyone connected, the players' games then stop calling GameFuse |
| `Kick(PlayerId, Reason)` / **Kick** | host only: removes a player; their session closes with `kicked` |
| `End(Results, MetadataJson)` / **End** | host only: saves each player's result (`FGFP2PResult`: `UserId`, `Score`, `bHasScore`, `Place`, `MetadataJson`) to their game round, then closes the session for everyone with `ended`. If GameFuse does not save them, `OnEndFailed` fires and the session stays open |
| `Leave()` / **Leave** | leaves; the session closes with `left` |
| `GetLastError()` / **Get Last Error** | why the last call returned false. Also set (and logged as a warning) when a `Lock`, `Kick` or `End` that returned true did not go through afterwards. A host-only call on a client returns false with `Only the host can ...` here |

### Events

| Event | Arguments | When |
| --- | --- | --- |
| `OnPlayers` / `OnPlayersNative` | `TArray<FGFP2PPlayer>` | someone joined, connected, dropped or left |
| `OnHost` / `OnHostNative` | the host, `bIsMe` | the host is first known, and whenever it changes. `IsHost()` is already right |
| `OnMessage` / `OnMessageNative` | type, data (JSON text / `FJsonValue`), the player who sent it | a message for this player |
| `OnState` / `OnStateNative` | the state and the patch (JSON text / `FJsonObject`) | after every change, on the host too. The patch is empty (null in C++) when the whole state was replaced |
| `OnRound` / `OnRoundNative` | `FGFP2PRound` | the game round was made, or a player was added to it |
| `OnReconnecting` / `OnReconnectingNative` | | lost the host; the plugin is getting back to it, or the host is changing |
| `OnReconnected` / `OnReconnectedNative` | | connected again |
| `OnClosed` / `OnClosedNative` | reason, detail | `ended` (the host ended the match), `kicked`, `left` (you called Leave), `lost` (could not connect, could not get back in time, or GameFuse refused this player's calls; the detail says which), `no_match` (nobody else joined the queue in time) |
| `OnEndFailed` / `OnEndFailedNative` | error | on the host: `End` did not go through (GameFuse could not be reached after three tries, or refused the results). The session is still open: call `End` again, or `Leave` |
| `OnConnectFailed` / `OnConnectFailedNative` | the player (`FGFP2PPlayer`) | on the host only, P2P setup only: a player was matched and has been in the room for 20 seconds, but their direct connection to the host never opened (a strict NAT or a VPN can block it). Once for that player; again only if they connected later and then got stuck again. The session stays open: wait, `Kick` the player, or go on without them. Never on a client, never for the host itself, never with the relay setup |

The plain names are for Blueprints and `AddDynamic` with a `UFUNCTION`; the `...Native` twins fire at the same moments and take a lambda. Message data and the state are converted only for what is bound (JSON text for the plain events, JSON objects for the `...Native` ones), so bind the one kind you use. Players, the host, messages (up to 200), the state, the round and closed that arrive before anything is bound are kept and delivered once something is.

### Good to know

- **The host decides.** Clients send the host what they want to do (`Send`); the host checks it, changes the state (`UpdateState`), and every player draws the game from the state. When the host changes, the new host keeps its copy of the state and the others get all of it again.
- **Join errors** carry `Error.Code`: `not_enabled` (multiplayer is off for the game), `wrong_setup` (the game is not set to P2P or relay), `country_not_allowed`, `not_found` (no room with that code), `full`, `plan_limit` (the game's account has used its P2P matchmaking for the month; the plan on the GameFuse dashboard sets how many), `no_direct` (this platform cannot connect directly; use the relay setup), `cancelled` (after `LeaveQueue`), `busy` (too many calls; try again in a moment).
- **When GameFuse is called.** While players are getting together: each join, and a `sync` call every second or two that carries the connection messages. Once every player is connected and the room is locked, nobody calls GameFuse. A dropped connection starts the calls again until that player is back. Clients get the game round (`GetRound`) from the host, so they do not ask GameFuse for it either.
- **Limits:** 2 to 16 players (2 to 32 on relay). One message's data, or the whole state, is at most 48 KB as JSON, and a message's type and data together at most 64 KB. A player's options are at most 4 KB.
- **A missed state change** mends itself: a client that sees a gap asks the host for the whole state (at most once a second), and the host sends it.
- **Waiting in a queue:** a `JoinQueue` session nobody else joins closes with `no_match` after 180 seconds (`SetNoMatchSeconds`).
- **While reconnecting**, a client's `Send` is dropped (it still returns true).
- **Your own STUN or TURN servers:** `SetIceServers` (Blueprint node **Set Ice Servers**) takes a list of `FGFP2PIceServer` (`Urls`, `Username`, `Credential`), for example a TURN server for players behind strict networks. GameFuse gives STUN servers by default: they only help players find each other's addresses, and no game data passes through them.
- **`End` only saves results to the game round.** Leaderboard entries, credits and items are added by each player's own game with the rest of the plugin, after `OnClosed` with `ended`.
- The guest token is saved in `GameUserSettings.ini` under `[GameFuse.Multiplayer]`, the same guest as `UGameFuseMultiplayer`.

### How it is built, and running the tests

- The core is in `Source/GameFuse/Private/Multiplayer/Core/GFP2P*`, plain C++17 like the rest of the multiplayer core: the session (who is host, the frames between players, the shared state and its merge patch, the events), the direct link (the room's `sync` call while players are connecting, offers and answers, taking over as host) and the relay link (built on the room-code client). Direct connections are behind a small interface, `IP2PPeer`.
- `Source/GameFuse/Private/Multiplayer/GameFuseP2PWebRTC.cpp` implements `IP2PPeer` with the engine's `WebRTC` module; `UGameFuseP2PMultiplayer` and `UGameFuseP2PSession` expose the core to C++ and Blueprints.
- The standalone tests (`Tests/Standalone/run_tests.sh`, names starting `p2p`) run the core against the same test stack: the relay setup against the real multiplayer host, and the direct setup with the fake GameFuse API's real routes and connections made inside the test process (`Tests/Standalone/FakePeers.h`).
- `Tests/Interop/run_unreal_p2p_tests.sh` (Mac) runs the automation tests `GameFuse.P2P.Session.ConnectFailed` (On Connect Failed from the core to the game, on a link made in the test) and `GameFuse.P2P.Direct.*` inside the editor: a match between two Unreal sessions over real WebRTC data channels, and a match between an Unreal session and a GameFuse JavaScript SDK player in Node, once with each as the host. It needs `node`, a checkout of `game-fuse-rails` and one of `game-fuse-js` (with `npm install` run) next to this repo, or `GAMEFUSE_MULTIPLAYER_DIR` and `GAMEFUSE_JS_DIR` pointing at them.
- **What was run with real WebRTC:** those automation tests, on a Mac (Apple silicon) with Unreal Engine 5.9. Windows, Linux, iOS and Android, and Unreal Engine 5.7 and 5.8, use the same code and the same engine WebRTC library and are built, but the real-WebRTC tests have not been run on them. If the engine has no WebRTC library for the platform you build for, the build prints one warning line, direct joins answer `no_direct`, and the relay setup still works.

## License

MIT. Use it, change it, ship it, sell games with it; no permission needed. See [LICENSE](LICENSE). It comes as-is: GameFuse keeps it working with current engine versions as best it can, but a copy you download may fall behind newer engines or service changes over time.
