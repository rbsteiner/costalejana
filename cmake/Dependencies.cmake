include(FetchContent)

# Every dependency is pinned twice: by commit (in the archive URL) and by the
# SHA-256 of the archive. A moved tag or a tampered download fails configure.

# JUCE 9.0.7
FetchContent_Declare(JUCE
    URL https://github.com/juce-framework/JUCE/archive/ae9ad0d7bc5f7a96d11c69b23c1560132aadb99a.tar.gz
    URL_HASH SHA256=3c9aff1431b167a504db8d1723a535eb6a8179058505eaa619f6043a715a3235
)

FetchContent_MakeAvailable(JUCE)
