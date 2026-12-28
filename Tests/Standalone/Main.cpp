// Standalone test runner for the GameFuse multiplayer core (see run_tests.sh).
//
//   ./build/gfmp_tests                 unit tests, then integration tests against the test stack
//   ./build/gfmp_tests --unit          unit tests only (no node needed)
//   ./build/gfmp_tests <text>          only tests whose name contains <text>
//
// Environment: GAMEFUSE_MULTIPLAYER_DIR (default: ../game-fuse-rails/multiplayer next to this
// repo), GFMP_RAILS_PORT (3193), GFMP_HOST_PORT (2693), GFMP_VERBOSE=1 to show the stack's output.

#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <string>

#include "IntegrationSupport.h"
#include "TestFramework.h"

#ifndef GFMP_REPO_ROOT
#define GFMP_REPO_ROOT "."
#endif

namespace GameFuseMPTest {

std::shared_ptr<FEventLoop> Loop()
{
	static std::shared_ptr<FEventLoop> Instance = std::make_shared<FEventLoop>();
	return Instance;
}

FTestStack& Stack()
{
	static FTestStack Instance;
	return Instance;
}

} // namespace GameFuseMPTest

namespace {

int EnvInt(const char* Name, int Fallback)
{
	const char* Text = std::getenv(Name);
	return Text ? std::atoi(Text) : Fallback;
}

void StopOnSignal(int Signal)
{
	GameFuseMPTest::Stack().Stop();
	std::_Exit(128 + Signal);
}

} // namespace

int main(int ArgCount, char** Args)
{
	using namespace GameFuseMPTest;
	std::signal(SIGPIPE, SIG_IGN);
	std::signal(SIGINT, StopOnSignal);
	std::signal(SIGTERM, StopOnSignal);

	bool bUnitOnly = false;
	std::string Filter;
	for (int Index = 1; Index < ArgCount; ++Index) {
		const std::string Arg = Args[Index];
		if (Arg == "--unit") {
			bUnitOnly = true;
		} else {
			Filter = Arg;
		}
	}

	int Passed = 0;
	int Failed = 0;
	bool bStackStarted = false;
	bool bStackFailed = false;
	for (const std::string Group : {"unit", "integration"}) {
		if (Group == "integration" && bUnitOnly) {
			break;
		}
		std::printf("== %s tests\n", Group.c_str());
		for (const FTestCase& Test : AllTests()) {
			if (Test.Group != Group || (!Filter.empty() && Test.Name.find(Filter) == std::string::npos)) {
				continue;
			}
			if (Group == "integration" && !bStackStarted && !bStackFailed) {
				const char* Dir = std::getenv("GAMEFUSE_MULTIPLAYER_DIR");
				const char* Root = std::getenv("GFMP_REPO_ROOT"); // run_tests.sh sets it
				const std::string MultiplayerDir = Dir ? Dir : std::string(Root ? Root : GFMP_REPO_ROOT) + "/../game-fuse-rails/multiplayer";
				std::string Error;
				bStackStarted = Stack().Start(MultiplayerDir, EnvInt("GFMP_RAILS_PORT", 3193), EnvInt("GFMP_HOST_PORT", 2693), Error);
				if (!bStackStarted) {
					bStackFailed = true;
					std::printf("  could not start the test stack: %s\n", Error.c_str());
				} else {
					std::printf("  test stack: api %s, host %s\n", Stack().ApiUrl.c_str(), Stack().HostUrl.c_str());
				}
			}
			if (Group == "integration" && bStackFailed) {
				std::printf("  FAIL  %s (no test stack)\n", Test.Name.c_str());
				++Failed;
				continue;
			}
			CurrentFailures() = 0;
			const double Started = Loop()->Now();
			Test.Body();
			const double Took = Loop()->Now() - Started;
			if (CurrentFailures() == 0) {
				std::printf("  pass  %s (%.2fs)\n", Test.Name.c_str(), Took);
				++Passed;
			} else {
				std::printf("  FAIL  %s (%d failed checks)\n", Test.Name.c_str(), CurrentFailures());
				++Failed;
			}
			std::fflush(stdout);
		}
	}
	Stack().Stop();
	std::printf("\n%d passed, %d failed\n", Passed, Failed);
	return Failed == 0 ? 0 : 1;
}
