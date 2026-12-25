set(engine "${CMAKE_CURRENT_BINARY_DIR}/scout-plugin-engine.wasm")
set(runner "${CMAKE_CURRENT_BINARY_DIR}/scout-plugin-runner${CMAKE_EXECUTABLE_SUFFIX}")
set(go_source "${CMAKE_CURRENT_SOURCE_DIR}/src/plugins/portable")
if(SCOUT_PREBUILT_RUNNER_DIR)
    foreach(output IN ITEMS "${engine}" "${runner}")
        get_filename_component(name "${output}" NAME)
        configure_file("${SCOUT_PREBUILT_RUNNER_DIR}/${name}" "${output}" COPYONLY)
    endforeach()
else()
    find_program(GO_EXECUTABLE go REQUIRED)
    add_custom_command(OUTPUT "${engine}"
        COMMAND ${CMAKE_COMMAND} -E env GOOS=wasip1 GOARCH=wasm CGO_ENABLED=0
                "${GO_EXECUTABLE}" build -mod=readonly -trimpath -o "${engine}" ./guest
        WORKING_DIRECTORY "${go_source}"
        DEPENDS "${go_source}/guest/main.go" "${go_source}/go.mod" "${go_source}/go.sum" VERBATIM)
    add_custom_command(OUTPUT "${runner}"
        COMMAND ${CMAKE_COMMAND} -E env CGO_ENABLED=0
                "${GO_EXECUTABLE}" build -mod=readonly -trimpath -o "${runner}" ./host
        WORKING_DIRECTORY "${go_source}"
        DEPENDS "${go_source}/host/main.go" "${go_source}/go.mod" "${go_source}/go.sum" VERBATIM)
endif()
add_custom_target(portable_plugin_runner DEPENDS "${engine}" "${runner}")
install(PROGRAMS "${runner}" DESTINATION lib/scout)
install(FILES "${engine}" DESTINATION lib/scout)
if(NOT APPLE)
    install(DIRECTORY assets/licenses/plugin-runner assets/licenses/hunspell DESTINATION share/licenses/scout)
endif()
