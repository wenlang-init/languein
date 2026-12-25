# Runs pinyin9_gui in hidden self-test mode and forwards its log to CTest output.
if(NOT DEFINED GUI OR NOT DEFINED LOG)
    message(FATAL_ERROR "GUI and LOG must be defined")
endif()
file(REMOVE "${LOG}")
execute_process(
    COMMAND "${GUI}" --self-test "${LOG}"
    RESULT_VARIABLE gui_result
    TIMEOUT 30
)
if(EXISTS "${LOG}")
    file(READ "${LOG}" gui_log)
    message("${gui_log}")
else()
    message("GUI self-test log was not created: ${LOG}")
endif()
if(NOT gui_result EQUAL 0)
    message(FATAL_ERROR "GUI self-test failed (exit ${gui_result})")
endif()
