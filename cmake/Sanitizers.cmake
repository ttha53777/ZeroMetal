function(zerometal_enable_sanitizers sanitizers)
  if(NOT sanitizers)
    return()
  endif()

  if("thread" IN_LIST sanitizers AND "address" IN_LIST sanitizers)
    message(FATAL_ERROR "ThreadSanitizer cannot be combined with AddressSanitizer")
  endif()

  list(JOIN sanitizers "," joined)
  add_compile_options(-fsanitize=${joined} -fno-sanitize-recover=all -fno-omit-frame-pointer)
  add_link_options(-fsanitize=${joined})
endfunction()
