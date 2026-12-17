# Applies PATCH_FILE with 'git apply' unless it is already applied.
# Not "git apply -R --check || git apply": with Ninja on Windows, cmd.exe
# would then silently skip the remaining commands of the patch step.

if (NOT PATCH_FILE)
  message(FATAL_ERROR "Usage: cmake -DPATCH_FILE=<patch> -P git_apply.cmake")
endif()

execute_process(COMMAND git apply --reverse --check "${PATCH_FILE}"
                RESULT_VARIABLE REVERSE_RESULT
                OUTPUT_QUIET ERROR_QUIET)

if (REVERSE_RESULT EQUAL 0)
  message(STATUS "Patch already applied: ${PATCH_FILE}")
else()
  execute_process(COMMAND git apply "${PATCH_FILE}"
                  RESULT_VARIABLE APPLY_RESULT)
  if (NOT APPLY_RESULT EQUAL 0)
    message(FATAL_ERROR "git apply ${PATCH_FILE} failed: ${APPLY_RESULT}")
  endif()
endif()
