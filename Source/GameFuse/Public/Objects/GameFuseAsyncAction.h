/**
 *  Copyright (c) 2026 GameFuse
 *  MIT License. See LICENSE in the plugin folder.
 *
 *  https://GameFuse.co/
 *  https://github.com/GameFuseCo/game-fuse-cpp
 */

#pragma once

#include "CoreMinimal.h"
#include "Kismet/BlueprintAsyncActionBase.h"
#include "GameFuseAsyncAction.generated.h"

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FGameFuseSuccess, const FString&, Response);

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FGameFuseFailure, const FString&, ErrorMessage);

UCLASS()
class UGameFuseAsyncAction : public UBlueprintAsyncActionBase
{
	GENERATED_BODY()
public:

	virtual void Activate() override;


	static UGameFuseAsyncAction* CreateAsyncAction();
	UPROPERTY(BlueprintAssignable)
	FGameFuseSuccess OnSuccess;

	UPROPERTY(BlueprintAssignable)
	FGameFuseFailure OnFailure;

	UFUNCTION()
	void HandleResponse(bool bSuccess, const FString& Response);
};