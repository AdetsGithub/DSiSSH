# Keep the pinned submodule unchanged. Compile a generated copy of userauth.c
# with the method-list ownership and authentication error fixes.
function(dsissh_patch_libssh2)
  set(original "${PROJECT_SOURCE_DIR}/src/userauth.c")
  file(SHA256 "${original}" revision)
  if(NOT revision STREQUAL "078c333a95e634352b91ee6d992a7da161c4184c25c8099409cdff2074f01c32")
    message(FATAL_ERROR "Review the DSiSSH userauth-list fix for this libssh2 revision")
  endif()
  file(READ "${original}" source)
  set(before "    if(session->userauth_list_state == libssh2_NB_state_idle) {\n        /* Zero the whole thing out */")
  set(after "    if(session->userauth_list_state == libssh2_NB_state_idle) {\n        if(session->userauth_list_data) {\n            LIBSSH2_FREE(session, session->userauth_list_data);\n            session->userauth_list_data = NULL;\n        }\n        /* Zero the whole thing out */")
  string(FIND "${source}" "${before}" match)
  if(match EQUAL -1)
    message(FATAL_ERROR "Review the DSiSSH userauth-list fix for this libssh2 revision")
  endif()
  string(REPLACE "${before}" "${after}" source "${source}")
  # A failed read is distinct from an explicit USERAUTH_FAILURE packet.
  string(REGEX REPLACE
    "LIBSSH2_ERROR_(PUBLICKEY_UNVERIFIED|AUTHENTICATION_FAILED),([\n ]+\"Waiting for (USERAUTH|publickey USERAUTH|keyboard ))"
    "rc ? rc : LIBSSH2_ERROR_PROTO,\\2"
    source "${source}")
  # Keep the keyboard response send error through the common cleanup path.
  string(REPLACE
    "session->userauth_kybd_state = libssh2_NB_state_idle;\n            return -1;"
    "session->userauth_kybd_state = libssh2_NB_state_idle;\n            return libssh2_session_last_errno(session);"
    source "${source}")
  set(patched "${CMAKE_BINARY_DIR}/dsissh-userauth.c")
  file(WRITE "${patched}" "${source}")
  foreach(target libssh2_static libssh2_shared)
    if(TARGET ${target})
      get_target_property(sources ${target} SOURCES)
      get_target_property(source_dir ${target} SOURCE_DIR)
      set(updated)
      set(replaced OFF)
      foreach(entry IN LISTS sources)
        if(entry STREQUAL "userauth.c" OR entry STREQUAL "${original}")
          list(APPEND updated "${patched}")
          set(replaced ON)
        elseif(IS_ABSOLUTE "${entry}")
          list(APPEND updated "${entry}")
        else()
          list(APPEND updated "${source_dir}/${entry}")
        endif()
      endforeach()
      if(NOT replaced)
        message(FATAL_ERROR "Cannot locate libssh2 userauth.c in ${target}")
      endif()
      set_property(TARGET ${target} PROPERTY SOURCES "${updated}")
      target_include_directories(${target} PRIVATE "${PROJECT_SOURCE_DIR}/src")
    endif()
  endforeach()
endfunction()
cmake_language(DEFER CALL dsissh_patch_libssh2)
