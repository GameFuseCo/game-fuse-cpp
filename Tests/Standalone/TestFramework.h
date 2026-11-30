// A very small test runner for the standalone tests.

#pragma once

#include <cstdio>
#include <functional>
#include <string>
#include <vector>

namespace GameFuseMPTest {

struct FTestCase
{
	std::string Name;
	std::string Group; // "unit" or "integration"
	std::function<void()> Body;
};

inline std::vector<FTestCase>& AllTests()
{
	static std::vector<FTestCase> Tests;
	return Tests;
}

struct FTestRegistrar
{
	FTestRegistrar(const char* Group, const char* Name, std::function<void()> Body)
	{
		AllTests().push_back(FTestCase{Name, Group, std::move(Body)});
	}
};

/** Failed checks in the test that is running. */
inline int& CurrentFailures()
{
	static int Failures = 0;
	return Failures;
}

inline void ReportFailure(const char* File, int Line, const std::string& What)
{
	++CurrentFailures();
	std::fprintf(stderr, "    FAILED %s:%d: %s\n", File, Line, What.c_str());
}

} // namespace GameFuseMPTest

#define GFMP_CONCAT_INNER(A, B) A##B
#define GFMP_CONCAT(A, B) GFMP_CONCAT_INNER(A, B)

#define GFMP_TEST(Group, Name)                                                                       \
	static void GFMP_CONCAT(TestBody_, __LINE__)();                                                  \
	static ::GameFuseMPTest::FTestRegistrar GFMP_CONCAT(TestRegistrar_, __LINE__)(Group, Name, GFMP_CONCAT(TestBody_, __LINE__)); \
	static void GFMP_CONCAT(TestBody_, __LINE__)()

#define UNIT_TEST(Name) GFMP_TEST("unit", Name)
#define INTEGRATION_TEST(Name) GFMP_TEST("integration", Name)

// CHECK records a failure and carries on; REQUIRE also ends the test.
#define CHECK(Condition)                                                          \
	do {                                                                          \
		if (!(Condition)) {                                                       \
			::GameFuseMPTest::ReportFailure(__FILE__, __LINE__, #Condition);      \
		}                                                                         \
	} while (0)

#define CHECK_EQ(Actual, Expected)                                                                                 \
	do {                                                                                                           \
		if (!((Actual) == (Expected))) {                                                                           \
			::GameFuseMPTest::ReportFailure(__FILE__, __LINE__, std::string(#Actual " == " #Expected));            \
		}                                                                                                          \
	} while (0)

#define REQUIRE(Condition)                                                        \
	do {                                                                          \
		if (!(Condition)) {                                                       \
			::GameFuseMPTest::ReportFailure(__FILE__, __LINE__, #Condition);      \
			return;                                                               \
		}                                                                         \
	} while (0)
