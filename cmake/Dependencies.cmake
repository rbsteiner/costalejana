include(FetchContent)

# Every dependency is pinned twice: by commit (in the archive URL) and by the
# SHA-256 of the archive. A moved tag or a tampered download fails configure.

# JUCE 9.0.7
FetchContent_Declare(JUCE
    URL https://github.com/juce-framework/JUCE/archive/ae9ad0d7bc5f7a96d11c69b23c1560132aadb99a.tar.gz
    URL_HASH SHA256=3c9aff1431b167a504db8d1723a535eb6a8179058505eaa619f6043a715a3235
)

# Catch2 3.16.1 (tag v3.16.1)
FetchContent_Declare(Catch2
    URL https://github.com/catchorg/Catch2/archive/08092139210881f01a34e60c5f2fd6afa0ea4024.tar.gz
    URL_HASH SHA256=c66daf9f31712f673ebdffb074c90b5d7e61ea50adc6a1d2db95e798af027940
)

# Unique test names from __LINE__ instead of __COUNTER__, which newer Clang
# flags as a C2y extension under -Wpedantic. Two TEST_CASEs never share a line.
set(CATCH_CONFIG_NO_COUNTER ON CACHE BOOL "" FORCE)

FetchContent_MakeAvailable(JUCE Catch2)
