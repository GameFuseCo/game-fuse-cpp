// Shared state for the integration tests (defined in Main.cpp).

#pragma once

#include <memory>

#include "PosixPlatform.h"

namespace GameFuseMPTest {

std::shared_ptr<FEventLoop> Loop();
FTestStack& Stack();

} // namespace GameFuseMPTest
