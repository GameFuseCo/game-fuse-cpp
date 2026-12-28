/**
 *  Copyright (c) 2026 GameFuse
 *  MIT License. See LICENSE in the plugin folder.
 *
 *  https://GameFuse.co/
 *  https://github.com/GameFuseCo/game-fuse-cpp
 */

#if WITH_AUTOMATION_TESTS
#include "Library/GameFuseLog.h"
#include "Misc/AutomationTest.h"
#include "Subsystems/GameFuseManager.h"
#include "Subsystems/GameFuseUser.h"
#include "Subsystems/GameFuseFriends.h"
#include "Commands/TestSuiteCommands.h"

BEGIN_DEFINE_SPEC(GameFuseFriendsSpec, "GameFuseTests.GameFuseFriends",
				  EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
UGameFuseManager* GameFuseManager;
UGameFuseUser* GameFuseUser;
UGameFuseFriends* GameFuseFriends;
UGameInstance* GameInstance;
UTestAPIHandler* TestAPIHandler;
TSharedPtr<FGFGameData> GameData;
TSharedPtr<FGFUserData> UserData1;
TSharedPtr<FGFUserData> UserData2;
bool bCleanupSuccess;
END_DEFINE_SPEC(GameFuseFriendsSpec);

void GameFuseFriendsSpec::Define()
{
	UE_LOG(LogGameFuse, Log, TEXT("GameFuseFriends::DEFINE was called"));
	// Setup
	GameInstance = NewObject<UGameInstance>();
	GameInstance->Init();

	// Get subsystems/ test api handler
	GameFuseManager = GameInstance->GetSubsystem<UGameFuseManager>();
	GameFuseUser = GameInstance->GetSubsystem<UGameFuseUser>();
	GameFuseFriends = GameInstance->GetSubsystem<UGameFuseFriends>();
	TestAPIHandler = NewObject<UTestAPIHandler>();

	// init testing data
	GameData = MakeShared<FGFGameData>();
	UserData1 = MakeShared<FGFUserData>();
	UserData2 = MakeShared<FGFUserData>();
	bCleanupSuccess = false;

	// TODO: add remove a friend test [request => accept => remove]

	Describe("GameFuseFriends", [this]() {
		// creates a game and 2 users to facilitate friend request testing
		// user 1 is signed in, user 2 is just created
		BeforeEach([this]() {
			ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this]() -> bool {
				if (GameFuseManager->IsSetUp()) {
					UE_LOG(LogGameFuse, Warning, TEXT("Game was already Setup"));
					GameFuseManager->ClearGameData();
					return false; // Keep waiting
				}
				UE_LOG(LogGameFuse, Log, TEXT("GameFuseManager cleanup complete"));
				return true;
			}));

			ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this]() -> bool {
				if (GameFuseUser->IsSignedIn()) {
					UE_LOG(LogGameFuse, Warning, TEXT("User was already Signed in"));
					GameFuseUser->LogOut();
					return false; // Keep waiting
				}
				UE_LOG(LogGameFuse, Log, TEXT("GameFuseUser cleanup complete"));
				return true;
			}));

			// Create and setup game
			ADD_LATENT_AUTOMATION_COMMAND(FSetupGame(TestAPIHandler, GameData, GameFuseManager, this, FGuid()));

			// Wait for GameFuseManager to be fully set up
			ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this]() -> bool {
				if (!GameFuseManager->IsSetUp()) {
					UE_LOG(LogGameFuse, Warning, TEXT("Waiting for GameFuseManager setup..."));
					return false; // Keep waiting
				}
				UE_LOG(LogGameFuse, Log, TEXT("GameFuseManager setup complete"));
				return true;
			}));

			// Create and sign in first user
			ADD_LATENT_AUTOMATION_COMMAND(FSetupUser(TestAPIHandler, GameData, UserData1, GameFuseUser, this));

			// Wait for first user to be fully signed in
			ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this]() -> bool {
				if (!GameFuseUser->IsSignedIn()) {
					UE_LOG(LogGameFuse, Warning, TEXT("Waiting for first user signin..."));
					return false; // Keep waiting
				}
				UE_LOG(LogGameFuse, Log, TEXT("First user signed in successfully"));
				return true;
			}));

			// Create second user
			ADD_LATENT_AUTOMATION_COMMAND(FCreateUser(TestAPIHandler, GameData, UserData2, this, FGuid()));
		});


		It("fetches an empty Steam friends list for a player who did not sign in with Steam", [this]() {
			ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this]() -> bool {
				FGFSteamFriendsCallback SteamFriendsCallback;
				SteamFriendsCallback.BindLambda([this](bool bSuccess, const TArray<FGFUserData>& SteamFriends, bool bPrivate) {
					AddInfo("FetchSteamFriends :: Verify Empty List");
					TestTrue("The request worked", bSuccess);
					TestEqual("No error code", GameFuseFriends->GetLastErrorCode(), 0);
					TestEqual("No error name", GameFuseFriends->GetLastErrorName(), FString());
					TestEqual("Should have no Steam friends", SteamFriends.Num(), 0);
					TestFalse("The list is not private", bPrivate);
					TestEqual("Cached Steam friends list is empty", GameFuseFriends->GetSteamFriendsList().Num(), 0);
					TestFalse("Cached private flag is false", GameFuseFriends->IsSteamFriendsListPrivate());
					// The test game has no Steam settings and the player has no Steam account:
					// the server names one of the two
					const FString Reason = GameFuseFriends->GetSteamFriendsUnavailableReason();
					TestTrue("The answer says why there are no Steam friends", Reason == TEXT("not_steam_player") || Reason == TEXT("steam_not_set_up"));
				});

				ADD_LATENT_AUTOMATION_COMMAND(FWaitForFGFResponse(GameFuseFriends->GetRequestHandler(),
																  GameFuseFriends->FetchSteamFriends(SteamFriendsCallback, true)));
				return true;
			}));
		});

		It("sends one Steam friends request for two calls and keeps the answer for the next call", [this]() {
			ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this]() -> bool {
				const TSharedRef<int32> Answers = MakeShared<int32>(0);
				FGFSteamFriendsCallback CountCallback;
				CountCallback.BindLambda([this, Answers](bool bSuccess, const TArray<FGFUserData>&, bool) {
					TestTrue("The request worked", bSuccess);
					++*Answers;
				});

				// Signing in dropped any kept answer, so the first call sends a request
				const FGuid First = GameFuseFriends->FetchSteamFriends(CountCallback);
				TestTrue("The first call sends a request", First.IsValid());
				TestEqual("One request under way", GameFuseFriends->GetRequestHandler()->GetNumActiveRequests(), 1);

				// A second call while the first is under way joins it, forced or not
				const FGuid Second = GameFuseFriends->FetchSteamFriends(CountCallback, true);
				TestEqual("The second call gives the ID of the fetch under way", Second, First);
				TestEqual("Still one request under way", GameFuseFriends->GetRequestHandler()->GetNumActiveRequests(), 1);
				TestEqual("No callback has run yet", *Answers, 0);

				ADD_LATENT_AUTOMATION_COMMAND(FWaitForFGFResponse(GameFuseFriends->GetRequestHandler(), First));

				ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, Answers, CountCallback]() -> bool {
					TestEqual("Both callbacks ran on the one answer", *Answers, 2);

					// Within 60 seconds: answered at once from the kept answer, nothing is sent
					const FGuid Kept = GameFuseFriends->FetchSteamFriends(CountCallback);
					TestFalse("No request for the kept answer", Kept.IsValid());
					TestEqual("Nothing under way", GameFuseFriends->GetRequestHandler()->GetNumActiveRequests(), 0);
					TestEqual("The callback ran at once", *Answers, 3);

					// bForce asks the server again
					const FGuid Forced = GameFuseFriends->FetchSteamFriends(CountCallback, true);
					TestTrue("A forced call sends a request", Forced.IsValid());
					ADD_LATENT_AUTOMATION_COMMAND(FWaitForFGFResponse(GameFuseFriends->GetRequestHandler(), Forced));
					ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, Answers]() -> bool {
						TestEqual("The forced call was answered", *Answers, 4);
						return true;
					}));
					return true;
				}));
				return true;
			}));
		});

		It("tells a Steam friends caller at once when nobody is signed in", [this]() {
			ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this]() -> bool {
				GameFuseUser->LogOut();

				bool bCalled = false;
				FGFSteamFriendsCallback SteamFriendsCallback;
				SteamFriendsCallback.BindLambda([this, &bCalled](bool bSuccess, const TArray<FGFUserData>& SteamFriends, bool bPrivate) {
					bCalled = true;
					TestFalse("The fetch failed", bSuccess);
					TestEqual("No Steam friends", SteamFriends.Num(), 0);
					TestFalse("Not private", bPrivate);
					TestFalse("There is a reason", GameFuseFriends->GetLastError().IsEmpty());
				});

				const FGuid RequestId = GameFuseFriends->FetchSteamFriends(SteamFriendsCallback);
				TestFalse("Nothing was sent", RequestId.IsValid());
				TestTrue("The callback ran before the call returned", bCalled);
				TestEqual("Signing out emptied the kept list", GameFuseFriends->GetSteamFriendsList().Num(), 0);
				return true;
			}));
		});

		It("sends and accepts a friend request", [this]() {
			ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this]() -> bool {
				FGFFriendRequestCallback SendCallback;
				SendCallback.BindLambda([this](const FGFFriendRequest& Request) {
					AddInfo("SendFriendRequest 1 :: Send Request");
					TestTrue("FriendshipId should be valid", Request.FriendshipId > 0);
					TestEqual("Request OtherUser Id", Request.OtherUser.Id, UserData2->Id);
					TestEqual("Request OtherUser Username", Request.OtherUser.Username, UserData2->Username);
				});

				ADD_LATENT_AUTOMATION_COMMAND(FWaitForFGFResponse(GameFuseFriends->GetRequestHandler(),
																  GameFuseFriends->SendFriendRequest(UserData2->Username, SendCallback)));

				// Verify the request was sent
				ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this]() -> bool {
					FGFFriendRequestsCallback OutgoingCallback;
					OutgoingCallback.BindLambda([this](const TArray<FGFFriendRequest>& Requests) {
						AddInfo("SendFriendRequest 2 :: Verify Outgoing Requests");
						TestEqual("Should have exactly one outgoing request", Requests.Num(), 1);
						if (Requests.Num() != 1) {
							AddError(FString::Printf(TEXT("Expected 1 outgoing request, got %d"), Requests.Num()));
							return;
						}

						// Verify outgoing request details
						const FGFFriendRequest& Request = Requests[0];
						TestEqual("Outgoing request OtherUser Id", Request.OtherUser.Id, UserData2->Id);
						TestEqual("Outgoing request OtherUser Username", Request.OtherUser.Username, UserData2->Username);
						TestTrue("FriendshipId should be valid", Request.FriendshipId > 0);
					});

					ADD_LATENT_AUTOMATION_COMMAND(FWaitForFGFResponse(GameFuseFriends->GetRequestHandler(),
																	  GameFuseFriends->FetchOutgoingFriendRequests(OutgoingCallback)));

					// Sign in second user to accept request
					ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this]() -> bool {
						FGFUserDataCallback SignInCallback;
						SignInCallback.BindLambda([this](bool bSuccess, const FGFUserData& UserData) {
							AddInfo("SendFriendRequest 3 :: Sign In Second User");
							TestTrue("Second user sign in succeeded", bSuccess);
							if (!bSuccess) {
								AddError(TEXT("Second user sign in failed"));
							}
						});

						ADD_LATENT_AUTOMATION_COMMAND(FWaitForFGFResponse(GameFuseUser->GetRequestHandler(),
																		  GameFuseUser->SignIn(UserData2->Username + "@gamefuse.com", "password", SignInCallback)));

						// Fetch incoming requests after sign in
						ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this]() -> bool {
							FGFFriendRequestsCallback FetchCallback;
							FetchCallback.BindLambda([this](const TArray<FGFFriendRequest>& IncomingRequests) {
								AddInfo("SendFriendRequest 4 :: Fetch Incoming Requests");
								TestEqual("Should have exactly one incoming request", IncomingRequests.Num(), 1);
								TestEqual("Callback matches internal state", IncomingRequests.Num(), GameFuseFriends->GetIncomingRequests().Num());

								if (IncomingRequests.Num() != 1) {
									AddError(FString::Printf(TEXT("Expected 1 incoming request, got %d"), IncomingRequests.Num()));
									return;
								}

								// Verify incoming request details and internal state
								const FGFFriendRequest& Request = IncomingRequests[0];
								const TArray<FGFFriendRequest>& InternalRequests = GameFuseFriends->GetIncomingRequests();

								TestEqual("Incoming request OtherUser Id", Request.OtherUser.Id, UserData1->Id);
								TestEqual("Incoming request OtherUser Username", Request.OtherUser.Username, UserData1->Username);
								TestTrue("FriendshipId should be valid", Request.FriendshipId > 0);

								// Verify internal state matches callback data
								TestEqual("Internal request matches callback request", InternalRequests[0], Request);
							});

							ADD_LATENT_AUTOMATION_COMMAND(FWaitForFGFResponse(GameFuseFriends->GetRequestHandler(),
																			  GameFuseFriends->FetchIncomingFriendRequests(FetchCallback)));

							// Accept the friend request
							ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this]() -> bool {
								const TArray<FGFFriendRequest>& IncomingRequests = GameFuseFriends->GetIncomingRequests();
								if (IncomingRequests.Num() != 1) {
									return true;
								}

								FGFFriendActionCallback AcceptCallback;
								AcceptCallback.BindLambda([this](bool bSuccess) {
									AddInfo("SendFriendRequest 5 :: Accept Request");
									TestTrue("Accept friend request succeeded", bSuccess);
									if (!bSuccess) {
										AddError(TEXT("Failed to accept friend request"));
									}
								});

								ADD_LATENT_AUTOMATION_COMMAND(FWaitForFGFResponse(GameFuseFriends->GetRequestHandler(),
																				  GameFuseFriends->AcceptFriendRequest(IncomingRequests[0].FriendshipId, AcceptCallback)));

								ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this]() -> bool {
									// Verify friendship was established
									FGFFriendsCallback FriendsCallback;
									FriendsCallback.BindLambda([this](const TArray<FGFUserData>& Friends) {
										AddInfo("SendFriendRequest 6 :: Verify Friends List");
										TestEqual("Should have exactly one friend", Friends.Num(), 1);
										TestEqual("Callback friends count matches internal state", Friends.Num(), GameFuseFriends->GetFriendsList().Num());

										if (Friends.Num() != 1) {
											AddError(FString::Printf(TEXT("Expected 1 friend, got %d"), Friends.Num()));
											return;
										}

										// Verify friend details and internal state
										const FGFUserData& Friend = Friends[0];
										const TArray<FGFUserData>& InternalFriends = GameFuseFriends->GetFriendsList();

										TestEqual("Friend Id", Friend.Id, UserData1->Id);
										TestEqual("Friend Username", Friend.Username, UserData1->Username);

										// Verify internal state matches callback data
										TestEqual("Internal friends list contains the same friend", InternalFriends[0], Friend);
									});

									ADD_LATENT_AUTOMATION_COMMAND(FWaitForFGFResponse(GameFuseFriends->GetRequestHandler(),
																					  GameFuseFriends->FetchMyFriendsList(FriendsCallback)));
									return true;
								}));
								return true;
							}));
							return true;
						}));
						return true;
					}));
					return true;
				}));
				return true;
			}));
		});

		It("sends and declines a friend request", [this]() {
			ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this]() -> bool {
				FGFFriendRequestCallback SendCallback;
				SendCallback.BindLambda([this](const FGFFriendRequest& Request) {
					AddInfo("DeclineFriendRequest 1 :: Send Request");
					TestTrue("FriendshipId should be valid", Request.FriendshipId > 0);
					TestEqual("Request OtherUser Id", Request.OtherUser.Id, UserData2->Id);
					TestEqual("Request OtherUser Username", Request.OtherUser.Username, UserData2->Username);
				});

				ADD_LATENT_AUTOMATION_COMMAND(FWaitForFGFResponse(GameFuseFriends->GetRequestHandler(),
																  GameFuseFriends->SendFriendRequest(UserData2->Username, SendCallback)));

				// Verify the request was sent
				ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this]() -> bool {
					FGFFriendRequestsCallback OutgoingCallback;
					OutgoingCallback.BindLambda([this](const TArray<FGFFriendRequest>& Requests) {
						AddInfo("DeclineFriendRequest 2 :: Verify Outgoing Requests");
						TestEqual("Should have exactly one outgoing request", Requests.Num(), 1);
						TestEqual("Callback matches internal state", Requests.Num(), GameFuseFriends->GetOutgoingRequests().Num());

						if (Requests.Num() != 1) {
							AddError(FString::Printf(TEXT("Expected 1 outgoing request, got %d"), Requests.Num()));
							return;
						}

						// Verify outgoing request details and internal state
						const FGFFriendRequest& Request = Requests[0];
						const TArray<FGFFriendRequest>& InternalRequests = GameFuseFriends->GetOutgoingRequests();

						TestEqual("Outgoing request OtherUser Id", Request.OtherUser.Id, UserData2->Id);
						TestEqual("Outgoing request OtherUser Username", Request.OtherUser.Username, UserData2->Username);
						TestTrue("FriendshipId should be valid", Request.FriendshipId > 0);

						// Verify internal state matches callback data
						TestEqual("Internal request matches callback request", InternalRequests[0], Request);
					});

					ADD_LATENT_AUTOMATION_COMMAND(FWaitForFGFResponse(GameFuseFriends->GetRequestHandler(),
																	  GameFuseFriends->FetchOutgoingFriendRequests(OutgoingCallback)));

					// Sign in second user to decline request
					ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this]() -> bool {
						FGFUserDataCallback SignInCallback;
						SignInCallback.BindLambda([this](bool bSuccess, const FGFUserData& UserData) {
							AddInfo("DeclineFriendRequest 3 :: Sign In Second User");
							TestTrue("Second user sign in succeeded", bSuccess);
							if (!bSuccess) {
								AddError(TEXT("Second user sign in failed"));
							}
						});

						ADD_LATENT_AUTOMATION_COMMAND(FWaitForFGFResponse(GameFuseUser->GetRequestHandler(),
																		  GameFuseUser->SignIn(UserData2->Username + "@gamefuse.com", "password", SignInCallback)));

						// Fetch incoming requests after sign in
						ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this]() -> bool {
							FGFFriendRequestsCallback FetchCallback;
							FetchCallback.BindLambda([this](const TArray<FGFFriendRequest>& IncomingRequests) {
								AddInfo("DeclineFriendRequest 4 :: Fetch Incoming Requests");
								TestEqual("Should have exactly one incoming request", IncomingRequests.Num(), 1);
								TestEqual("Callback matches internal state", IncomingRequests.Num(), GameFuseFriends->GetIncomingRequests().Num());

								if (IncomingRequests.Num() != 1) {
									AddError(FString::Printf(TEXT("Expected 1 incoming request, got %d"), IncomingRequests.Num()));
									return;
								}

								// Verify incoming request details and internal state
								const FGFFriendRequest& Request = IncomingRequests[0];
								const TArray<FGFFriendRequest>& InternalRequests = GameFuseFriends->GetIncomingRequests();

								TestEqual("Incoming request OtherUser Id", Request.OtherUser.Id, UserData1->Id);
								TestEqual("Incoming request OtherUser Username", Request.OtherUser.Username, UserData1->Username);
								TestTrue("FriendshipId should be valid", Request.FriendshipId > 0);

								// Verify internal state matches callback data
								TestEqual("Internal request matches callback request", InternalRequests[0], Request);
							});

							ADD_LATENT_AUTOMATION_COMMAND(FWaitForFGFResponse(GameFuseFriends->GetRequestHandler(),
																			  GameFuseFriends->FetchIncomingFriendRequests(FetchCallback)));

							// Decline the friend request
							ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this]() -> bool {
								const TArray<FGFFriendRequest>& IncomingRequests = GameFuseFriends->GetIncomingRequests();
								if (IncomingRequests.Num() != 1) {
									return true;
								}

								FGFFriendActionCallback DeclineCallback;
								DeclineCallback.BindLambda([this](bool bSuccess) {
									AddInfo("DeclineFriendRequest 5 :: Decline Request");
									TestTrue("Decline friend request succeeded", bSuccess);
									if (!bSuccess) {
										AddError(TEXT("Failed to decline friend request"));
									}
								});

								ADD_LATENT_AUTOMATION_COMMAND(FWaitForFGFResponse(GameFuseFriends->GetRequestHandler(),
																				  GameFuseFriends->DeclineFriendRequest(IncomingRequests[0].FriendshipId, DeclineCallback)));

								// Verify request was removed
								ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this]() -> bool {
									FGFFriendRequestsCallback VerifyCallback;
									VerifyCallback.BindLambda([this](const TArray<FGFFriendRequest>& Requests) {
										AddInfo("DeclineFriendRequest 6 :: Verify Request Removed");
										TestEqual("Should have no incoming requests", Requests.Num(), 0);
										TestEqual("Internal incoming requests should be empty", GameFuseFriends->GetIncomingRequests().Num(), 0);
										TestEqual("Callback matches internal state", Requests, GameFuseFriends->GetIncomingRequests());
									});

									ADD_LATENT_AUTOMATION_COMMAND(FWaitForFGFResponse(GameFuseFriends->GetRequestHandler(),
																					  GameFuseFriends->FetchIncomingFriendRequests(VerifyCallback)));
									return true;
								}));
								return true;
							}));
							return true;
						}));
						return true;
					}));
					return true;
				}));
				return true;
			}));
		});

		It("sends and cancels a friend request", [this]() {
			ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this]() -> bool {
				FGFFriendRequestCallback SendCallback;
				SendCallback.BindLambda([this](const FGFFriendRequest& Request) {
					AddInfo("CancelFriendRequest 1 :: Send Request");
					TestTrue("FriendshipId should be valid", Request.FriendshipId > 0);
					TestEqual("Request OtherUser Id", Request.OtherUser.Id, UserData2->Id);
					TestEqual("Request OtherUser Username", Request.OtherUser.Username, UserData2->Username);
				});

				ADD_LATENT_AUTOMATION_COMMAND(FWaitForFGFResponse(GameFuseFriends->GetRequestHandler(),
																  GameFuseFriends->SendFriendRequest(UserData2->Username, SendCallback)));

				// Verify the request was sent
				ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this]() -> bool {
					FGFFriendRequestsCallback OutgoingCallback;
					OutgoingCallback.BindLambda([this](const TArray<FGFFriendRequest>& Requests) {
						AddInfo("CancelFriendRequest 2 :: Verify Outgoing Requests");
						TestEqual("Should have exactly one outgoing request", Requests.Num(), 1);
						if (Requests.Num() != 1) {
							AddError(FString::Printf(TEXT("Expected 1 outgoing request, got %d"), Requests.Num()));
							return;
						}

						// Verify outgoing request details
						const FGFFriendRequest& Request = Requests[0];
						TestEqual("Outgoing request OtherUser Id", Request.OtherUser.Id, UserData2->Id);
						TestEqual("Outgoing request OtherUser Username", Request.OtherUser.Username, UserData2->Username);
						TestTrue("FriendshipId should be valid", Request.FriendshipId > 0);

						// Cancel the request
						FGFFriendActionCallback CancelCallback;
						CancelCallback.BindLambda([this](bool bSuccess) {
							AddInfo("CancelFriendRequest 3 :: Cancel Request");
							TestTrue("Cancel friend request succeeded", bSuccess);
							if (!bSuccess) {
								AddError(TEXT("Failed to cancel friend request"));
							}
						});

						ADD_LATENT_AUTOMATION_COMMAND(FWaitForFGFResponse(GameFuseFriends->GetRequestHandler(),
																		  GameFuseFriends->CancelFriendRequest(Request.FriendshipId, CancelCallback)));

						// Verify request was removed
						ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this]() -> bool {
							FGFFriendRequestsCallback VerifyCallback;
							VerifyCallback.BindLambda([this](const TArray<FGFFriendRequest>& Requests) {
								AddInfo("CancelFriendRequest 4 :: Verify Request Removed");
								TestEqual("Should have no outgoing requests", Requests.Num(), 0);
								TestEqual("Internal outgoing requests should be empty", GameFuseFriends->GetOutgoingRequests().Num(), 0);
								TestEqual("Callback matches internal state", Requests, GameFuseFriends->GetOutgoingRequests());
							});

							ADD_LATENT_AUTOMATION_COMMAND(FWaitForFGFResponse(GameFuseFriends->GetRequestHandler(),
																			  GameFuseFriends->FetchOutgoingFriendRequests(VerifyCallback)));
							return true;
						}));
					});

					ADD_LATENT_AUTOMATION_COMMAND(FWaitForFGFResponse(GameFuseFriends->GetRequestHandler(),
																	  GameFuseFriends->FetchOutgoingFriendRequests(OutgoingCallback)));
					return true;
				}));
				return true;
			}));
		});

		It("unfriends a player", [this]() {
			ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this]() -> bool {
				FGFFriendRequestCallback SendCallback;
				SendCallback.BindLambda([this](const FGFFriendRequest& Request) {
					AddInfo("UnfriendPlayer 1 :: Send Request");
					TestTrue("FriendshipId should be valid", Request.FriendshipId > 0);
					TestEqual("Request OtherUser Id", Request.OtherUser.Id, UserData2->Id);
					TestEqual("Request OtherUser Username", Request.OtherUser.Username, UserData2->Username);
				});

				ADD_LATENT_AUTOMATION_COMMAND(FWaitForFGFResponse(GameFuseFriends->GetRequestHandler(),
																  GameFuseFriends->SendFriendRequest(UserData2->Username, SendCallback)));

				// Verify the request was sent
				ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this]() -> bool {
					FGFFriendRequestsCallback OutgoingCallback;
					OutgoingCallback.BindLambda([this](const TArray<FGFFriendRequest>& Requests) {
						AddInfo("UnfriendPlayer 2 :: Verify Outgoing Requests");
						TestEqual("Should have exactly one outgoing request", Requests.Num(), 1);
						TestEqual("Callback matches internal state", Requests.Num(), GameFuseFriends->GetOutgoingRequests().Num());

						if (Requests.Num() != 1) {
							AddError(FString::Printf(TEXT("Expected 1 outgoing request, got %d"), Requests.Num()));
							return;
						}

						// Verify outgoing request details and internal state
						const FGFFriendRequest& Request = Requests[0];
						const TArray<FGFFriendRequest>& InternalRequests = GameFuseFriends->GetOutgoingRequests();

						TestEqual("Outgoing request OtherUser Id", Request.OtherUser.Id, UserData2->Id);
						TestEqual("Outgoing request OtherUser Username", Request.OtherUser.Username, UserData2->Username);
						TestTrue("FriendshipId should be valid", Request.FriendshipId > 0);

						// Verify internal state matches callback data
						TestEqual("Internal request matches callback request", InternalRequests[0], Request);
					});

					ADD_LATENT_AUTOMATION_COMMAND(FWaitForFGFResponse(GameFuseFriends->GetRequestHandler(),
																	  GameFuseFriends->FetchOutgoingFriendRequests(OutgoingCallback)));

					// Sign in second user to accept request
					ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this]() -> bool {
						FGFUserDataCallback SignInCallback;
						SignInCallback.BindLambda([this](bool bSuccess, const FGFUserData& UserData) {
							AddInfo("UnfriendPlayer 3 :: Sign In Second User");
							TestTrue("Second user sign in succeeded", bSuccess);
							if (!bSuccess) {
								AddError(TEXT("Second user sign in failed"));
							}
						});

						ADD_LATENT_AUTOMATION_COMMAND(FWaitForFGFResponse(GameFuseUser->GetRequestHandler(),
																		  GameFuseUser->SignIn(UserData2->Username + "@gamefuse.com", "password", SignInCallback)));

						// Fetch incoming requests after sign in
						ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this]() -> bool {
							FGFFriendRequestsCallback FetchCallback;
							FetchCallback.BindLambda([this](const TArray<FGFFriendRequest>& IncomingRequests) {
								AddInfo("UnfriendPlayer 4 :: Fetch Incoming Requests");
								TestEqual("Should have exactly one incoming request", IncomingRequests.Num(), 1);
								TestEqual("Callback matches internal state", IncomingRequests.Num(), GameFuseFriends->GetIncomingRequests().Num());

								if (IncomingRequests.Num() != 1) {
									AddError(FString::Printf(TEXT("Expected 1 incoming request, got %d"), IncomingRequests.Num()));
									return;
								}

								// Verify incoming request details and internal state
								const FGFFriendRequest& Request = IncomingRequests[0];
								const TArray<FGFFriendRequest>& InternalRequests = GameFuseFriends->GetIncomingRequests();

								TestEqual("Incoming request OtherUser Id", Request.OtherUser.Id, UserData1->Id);
								TestEqual("Incoming request OtherUser Username", Request.OtherUser.Username, UserData1->Username);
								TestTrue("FriendshipId should be valid", Request.FriendshipId > 0);

								// Verify internal state matches callback data
								TestEqual("Internal request matches callback request", InternalRequests[0], Request);
							});

							ADD_LATENT_AUTOMATION_COMMAND(FWaitForFGFResponse(GameFuseFriends->GetRequestHandler(),
																			  GameFuseFriends->FetchIncomingFriendRequests(FetchCallback)));

							// Accept the friend request
							ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this]() -> bool {
								const TArray<FGFFriendRequest>& IncomingRequests = GameFuseFriends->GetIncomingRequests();
								if (IncomingRequests.Num() != 1) {
									return true;
								}

								FGFFriendActionCallback AcceptCallback;
								AcceptCallback.BindLambda([this](bool bSuccess) {
									AddInfo("UnfriendPlayer 5 :: Accept Request");
									TestTrue("Accept friend request succeeded", bSuccess);
									if (!bSuccess) {
										AddError(TEXT("Failed to accept friend request"));
									}
								});

								ADD_LATENT_AUTOMATION_COMMAND(FWaitForFGFResponse(GameFuseFriends->GetRequestHandler(),
																				  GameFuseFriends->AcceptFriendRequest(IncomingRequests[0].FriendshipId, AcceptCallback)));

								// Verify friendship was established and unfriend
								FGFFriendsCallback FriendsCallback;
								FriendsCallback.BindLambda([this](const TArray<FGFUserData>& Friends) {
									AddInfo("UnfriendPlayer 6 :: Verify Friends List");
									TestEqual("Should have exactly one friend", Friends.Num(), 1);
									TestEqual("Callback friends count matches internal state", Friends.Num(), GameFuseFriends->GetFriendsList().Num());

									if (Friends.Num() != 1) {
										AddError(FString::Printf(TEXT("Expected 1 friend, got %d"), Friends.Num()));
										return;
									}

									// Verify friend details and unfriend
									const FGFUserData& Friend = Friends[0];
									const TArray<FGFUserData>& InternalFriends = GameFuseFriends->GetFriendsList();

									TestEqual("Friend Id", Friend.Id, UserData1->Id);
									TestEqual("Friend Username", Friend.Username, UserData1->Username);

									// Verify internal state matches callback data
									TestEqual("Internal friends list contains the same friend", InternalFriends[0], Friend);

									// Unfriend the player
									FGFFriendActionCallback UnfriendCallback;
									UnfriendCallback.BindLambda([this](bool bSuccess) {
										AddInfo("UnfriendPlayer 7 :: Unfriend Player");
										TestTrue("Unfriend player succeeded", bSuccess);
										if (!bSuccess) {
											AddError(TEXT("Failed to unfriend player"));
										}
									});

									ADD_LATENT_AUTOMATION_COMMAND(FWaitForFGFResponse(GameFuseFriends->GetRequestHandler(),
																					  GameFuseFriends->UnfriendPlayer(Friend.Id, UnfriendCallback)));

									// Verify friends list after unfriending
									FGFFriendsCallback VerifyCallback;
									VerifyCallback.BindLambda([this](const TArray<FGFUserData>& Friends) {
										AddInfo("VerifyFriends :: Verify Friends");
										TestEqual("Should have no friends", Friends.Num(), 0);
									});

									ADD_LATENT_AUTOMATION_COMMAND(FWaitForFGFResponse(GameFuseFriends->GetRequestHandler(),
																					  GameFuseFriends->FetchMyFriendsList(VerifyCallback)));
								});


								return true;
							}));
							return true;
						}));
						return true;
					}));
					return true;
				}));
				return true;
			}));
		});

		It("fetches another users friend list", [this]()
		{
			ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this]() -> bool
			{
				// Step 1: User1 sends a friend request to User2.
				FGFFriendRequestCallback SendCallback;
				SendCallback.BindLambda([this](const FGFFriendRequest& Request)
				{
					AddInfo("FetchUserFriendsList 1 :: Send Request");
					TestTrue("FriendshipId should be valid", Request.FriendshipId > 0);
				});
				ADD_LATENT_AUTOMATION_COMMAND(FWaitForFGFResponse(GameFuseFriends->GetRequestHandler(),
																  GameFuseFriends->SendFriendRequest(
																	  UserData2->Username, SendCallback)));

				// Step 2: User2 signs in.
				ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this]() -> bool
				{
					FGFUserDataCallback SignInCallback;
					SignInCallback.BindLambda([this](bool bSuccess, const FGFUserData& UserData)
					{
						AddInfo("FetchUserFriendsList 2 :: Sign In Second User");
						TestTrue("Second user sign in succeeded", bSuccess);
					});
					ADD_LATENT_AUTOMATION_COMMAND(FWaitForFGFResponse(GameFuseUser->GetRequestHandler(),
																	  GameFuseUser->SignIn(
																		  UserData2->Username + "@gamefuse.com", "password",
																		  SignInCallback)));

					// Step 3: User2 fetches incoming requests and accepts.
					ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this]() -> bool
					{
						FGFFriendRequestsCallback FetchCallback;
						FetchCallback.BindLambda([this](const TArray<FGFFriendRequest>& IncomingRequests)
						{
							AddInfo("FetchUserFriendsList 3 :: Fetch and Accept Request");
							TestEqual("Should have one incoming request", IncomingRequests.Num(), 1);
							if (IncomingRequests.Num() == 1)
							{
								FGFFriendActionCallback AcceptCallback;
								AcceptCallback.BindLambda([this](bool bSuccess)
								{
									TestTrue("Accept friend request succeeded", bSuccess);
								});
								ADD_LATENT_AUTOMATION_COMMAND(FWaitForFGFResponse(GameFuseFriends->GetRequestHandler(),
																				  GameFuseFriends->AcceptFriendRequest(
																					  IncomingRequests[0].FriendshipId,
																					  AcceptCallback)));
							}
						});
						ADD_LATENT_AUTOMATION_COMMAND(FWaitForFGFResponse(GameFuseFriends->GetRequestHandler(),
																		  GameFuseFriends->FetchIncomingFriendRequests(
																			  FetchCallback)));

						// Step 4: User1 signs back in.
						ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this]() -> bool
						{
							FGFUserDataCallback SignInCallback;
							SignInCallback.BindLambda([this](bool bSuccess, const FGFUserData& UserData)
							{
								AddInfo("FetchUserFriendsList 4 :: Sign In First User");
								TestTrue("First user sign in succeeded", bSuccess);
							});
							ADD_LATENT_AUTOMATION_COMMAND(FWaitForFGFResponse(GameFuseUser->GetRequestHandler(),
																			  GameFuseUser->SignIn(
																				  UserData1->Username + "@gamefuse.com", "password",
																				  SignInCallback)));

							// Step 5: User1 fetches User2's friend list.
							ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this]() -> bool
							{
								FGFFriendsCallback FriendsCallback;
								FriendsCallback.BindLambda([this](const TArray<FGFUserData>& Friends)
								{
									AddInfo("FetchUserFriendsList 5 :: Verify Friends List");
									TestEqual("User2 should have exactly one friend", Friends.Num(), 1);
									if (Friends.Num() == 1)
									{
										TestEqual("Friend Id should be User1's Id", Friends[0].Id, UserData1->Id);
										TestEqual("Friend Username should be User1's Username", Friends[0].Username,
												  UserData1->Username);
									}
								});
								ADD_LATENT_AUTOMATION_COMMAND(FWaitForFGFResponse(GameFuseFriends->GetRequestHandler(),
																				  GameFuseFriends->FetchUserFriendsList(
																					  UserData2->Id, FriendsCallback)));
								return true;
							}));
							return true;
						}));
						return true;
					}));
					return true;
				}));
				return true;
			}));
		});
	});
}

#endif