/**
 *  Copyright (c) 2026 GameFuse
 *  All rights reserved.
 *
 *  https://GameFuse.co/
 *  https://github.com/GameFuseCo/game-fuse-cpp
 */

#pragma once

#include "CoreMinimal.h"
#include "API/TestAPIHandler.h"
#include "Modules/ModuleManager.h"
#include "Subsystems/GameFuseManager.h"

class FGameFuseTestsModule : public IModuleInterface
{
public:

	virtual void StartupModule() override;
	virtual void ShutdownModule() override;

};