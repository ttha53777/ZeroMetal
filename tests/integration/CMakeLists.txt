# Process-level checks of the built executable.
add_test(NAME cli.version COMMAND zerometal --version)
set_tests_properties(cli.version PROPERTIES PASS_REGULAR_EXPRESSION "^zerometal ${PROJECT_VERSION}\n$" LABELS
                                                                    integration)

add_test(NAME cli.unknown_command_fails COMMAND zerometal boot)
set_tests_properties(cli.unknown_command_fails PROPERTIES WILL_FAIL TRUE LABELS integration)
