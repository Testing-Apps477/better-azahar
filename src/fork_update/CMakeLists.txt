# Kept apart from citra_qt so that the tests can use it.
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

if (ENABLE_TESTS)
    # Not part of the other tests, as those don't need Qt. It has its own folder so that its
    # libraries don't get in the way of the ones that are bundled with the emulator.
    add_executable(fork_update_tests tests.cpp)
    set_target_properties(fork_update_tests PROPERTIES
        RUNTIME_OUTPUT_DIRECTORY "${PROJECT_BINARY_DIR}/bin/fork_update_tests"
    )
    target_link_libraries(fork_update_tests PRIVATE fork_update catch2)
    create_target_directory_groups(fork_update_tests)

    add_test(NAME fork_update_tests COMMAND fork_update_tests)
    if (WIN32)
        set_tests_properties(fork_update_tests PROPERTIES
            ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:${QT_TARGET_PATH}/bin"
        )
    endif()
endif()
