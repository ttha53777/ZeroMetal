if(ZEROMETAL_ENABLE_CLANG_TIDY)
  find_program(ZEROMETAL_CLANG_TIDY NAMES clang-tidy-18 clang-tidy REQUIRED)
endif()

# Enables clang-tidy on a project-owned target when requested.
function(zerometal_enable_static_analysis target)
  if(ZEROMETAL_ENABLE_CLANG_TIDY)
    set_target_properties(${target} PROPERTIES CXX_CLANG_TIDY "${ZEROMETAL_CLANG_TIDY}")
  endif()
endfunction()
