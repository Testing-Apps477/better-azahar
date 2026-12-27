# Kept apart from citra_qt so that the unit tests can use it.
add_library(fork_update STATIC
    fork_update.cpp
    fork_update.h
)

target_link_libraries(fork_update PUBLIC Qt6::Core Qt6::Network)
target_compile_definitions(fork_update PRIVATE
    FORK_REPOSITORY="${FORK_REPOSITORY}"
    FORK_RELEASE="${FORK_RELEASE}"
    FORK_OFFICIAL_VERSION="${FORK_OFFICIAL_VERSION}"
)

create_target_directory_groups(fork_update)
