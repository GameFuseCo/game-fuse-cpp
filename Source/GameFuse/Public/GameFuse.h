/**
 *  Copyright (c) 2023-11-06 GameFuse
 *  All rights reserved.
 *
 *  https://GameFuse.co/
 *  https://github.com/GameFuseCo/game-fuse-cpp
 */

#pragma once

#include "CoreMinimal.h"
#include "Modules/ModuleManager.h"



class FGameFuseModule : public IModuleInterface
{
public:

	/** IModuleInterface implementation */
	virtual void StartupModule() override;
	virtual void ShutdownModule() override;
};
