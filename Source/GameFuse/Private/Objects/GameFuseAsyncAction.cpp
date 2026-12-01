/**
 *  Copyright (c) 2026 GameFuse
 *  MIT License. See LICENSE in the plugin folder.
 *
 *  https://GameFuse.co/
 *  https://github.com/GameFuseCo/game-fuse-cpp
 */


#include "Objects/GameFuseAsyncAction.h"

void UGameFuseAsyncAction::Activate()
{
	Super::Activate();
}

UGameFuseAsyncAction* UGameFuseAsyncAction::CreateAsyncAction()
{
	UGameFuseAsyncAction* Action = NewObject<UGameFuseAsyncAction>();

	return Action;
}

void UGameFuseAsyncAction::HandleResponse(bool bSuccess, const FString& Response)
{
	if (bSuccess)
	{
		OnSuccess.Broadcast(Response);
	}
	else
	{
		OnFailure.Broadcast(Response);
	}
}