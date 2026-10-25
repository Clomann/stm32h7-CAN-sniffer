if(NOT DEFINED DIR)
    message(FATAL_ERROR "remove_gcda.cmake requires -DDIR")
endif()

# gcov counters of earlier runs, or of objects rebuilt since, are removed so a
# test run reports only itself.
file(GLOB_RECURSE _gcda_files "${DIR}/*.gcda")
if(_gcda_files)
    file(REMOVE ${_gcda_files})
endif()
