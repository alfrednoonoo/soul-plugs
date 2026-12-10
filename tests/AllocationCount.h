#pragma once

// Counts operator new calls on this thread between begin and end. The replacement operator new is
// in HostTests.cpp, which every test build compiles.
namespace fancy::test
{
void beginAllocationCount();
int endAllocationCount();
} // namespace fancy::test
