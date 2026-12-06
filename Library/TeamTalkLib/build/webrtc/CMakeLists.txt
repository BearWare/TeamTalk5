project(WebRTC)

include(ExternalProject)

##################################################
# WebRTC
##################################################

set (WEBRTC_PATH "" CACHE PATH "Folder where WebRTC is checked out, i.e. the folder that contains .gclient and src")

set (TOOLCHAIN_INSTALL_PREFIX_WEBRTC ${TOOLCHAIN_INSTALL_PREFIX}/webrtc)

if (TOOLCHAIN_BUILD_EXTERNALPROJECTS)
  if (NOT WEBRTC_PATH)
    message(FATAL_ERROR "WEBRTC_PATH is not set. Check out WebRTC as described in Library/TeamTalkLib/README.md and pass its folder to CMake with -DWEBRTC_PATH=<folder>. To build without WebRTC run CMake with -DFEATURE_WEBRTC=OFF")
  endif()
  set (WEBRTC_SOURCE_ROOT ${WEBRTC_PATH}/src)
endif()

if (MSVC)
  if (${CMAKE_SIZEOF_VOID_P} EQUAL 8)
    if (IS_ABSOLUTE ${TOOLCHAIN_INSTALL_PREFIX})
      set (WEBRTC_INSTALL_ROOT ${TOOLCHAIN_INSTALL_PREFIX_WEBRTC}/x64)
    else()
      set (WEBRTC_INSTALL_ROOT ${CMAKE_CURRENT_BINARY_DIR}/${TOOLCHAIN_INSTALL_PREFIX_WEBRTC}/x64)
    endif()
    set (WEBRTC_ARCH x64)
  else()
    if (IS_ABSOLUTE ${TOOLCHAIN_INSTALL_PREFIX})
      set (WEBRTC_INSTALL_ROOT ${TOOLCHAIN_INSTALL_PREFIX_WEBRTC}/x86)
    else()
      set (WEBRTC_INSTALL_ROOT ${CMAKE_CURRENT_BINARY_DIR}/${TOOLCHAIN_INSTALL_PREFIX_WEBRTC}/x86)
    endif()
    set (WEBRTC_ARCH x86)
  endif()

  if (TOOLCHAIN_BUILD_EXTERNALPROJECTS)

    # To list possible args for "gn gen" use: gn args --list OUTPUTDIR
    configure_file(${CMAKE_CURRENT_LIST_DIR}/args.gn_win_debug ${WEBRTC_INSTALL_ROOT}/lib/debug/args.gn @ONLY)
    configure_file(${CMAKE_CURRENT_LIST_DIR}/args.gn_win_release ${WEBRTC_INSTALL_ROOT}/lib/release/args.gn @ONLY)

    file(TO_NATIVE_PATH ${WEBRTC_SOURCE_ROOT} WEBRTC_SOURCE_ROOT_NATIVE)
    file(TO_NATIVE_PATH ${WEBRTC_INSTALL_ROOT} WEBRTC_INSTALL_ROOT_NATIVE)

    configure_file(${CMAKE_CURRENT_LIST_DIR}/webrtc_cfg_win.bat_sample ${CMAKE_CURRENT_BINARY_DIR}/webrtc_cfg_win.bat)
    configure_file(${CMAKE_CURRENT_LIST_DIR}/webrtc_copy_win.bat_sample ${CMAKE_CURRENT_BINARY_DIR}/webrtc_copy_win.bat)

    ExternalProject_Add(webrtc-src
      SOURCE_DIR        ${WEBRTC_SOURCE_ROOT}
      INSTALL_DIR       ${WEBRTC_INSTALL_ROOT}
      CONFIGURE_COMMAND ${CMAKE_CURRENT_BINARY_DIR}/webrtc_cfg_win.bat
      COMMAND           cd ${WEBRTC_SOURCE_ROOT}
      COMMAND           CALL gn gen <INSTALL_DIR>\\lib\\debug
      COMMAND           CALL gn gen <INSTALL_DIR>\\lib\\release
      BUILD_COMMAND     ${CMAKE_CURRENT_BINARY_DIR}/webrtc_cfg_win.bat
      COMMAND           CALL ninja ${TOOLCHAIN_BUILD_MAKEJOBS} -C <INSTALL_DIR>\\lib\\debug teamtalk
      COMMAND           CALL ninja ${TOOLCHAIN_BUILD_MAKEJOBS} -C <INSTALL_DIR>\\lib\\release teamtalk
      INSTALL_COMMAND   ${CMAKE_COMMAND} -E rm -rf ${WEBRTC_INSTALL_ROOT}/include
      COMMAND           ${CMAKE_CURRENT_BINARY_DIR}/webrtc_copy_win.bat
      BUILD_BYPRODUCTS  <INSTALL_DIR>/lib/debug/obj/modules/audio_processing/teamtalk.lib
      <INSTALL_DIR>/lib/release/obj/modules/audio_processing/teamtalk.lib
      )

    file(MAKE_DIRECTORY ${WEBRTC_INSTALL_ROOT}/include)
    file(MAKE_DIRECTORY ${WEBRTC_INSTALL_ROOT}/include/third_party/abseil-cpp)
  endif()

  if (${CMAKE_SIZEOF_VOID_P} EQUAL 8)
    add_library(webrtc STATIC IMPORTED GLOBAL)
    if (TOOLCHAIN_BUILD_EXTERNALPROJECTS)
      add_dependencies(webrtc webrtc-src)
    endif()
    target_include_directories (webrtc INTERFACE
      ${WEBRTC_INSTALL_ROOT}/include
      ${WEBRTC_INSTALL_ROOT}/include/third_party/abseil-cpp)
    set_target_properties(webrtc PROPERTIES
      IMPORTED_LOCATION_DEBUG ${WEBRTC_INSTALL_ROOT}/lib/debug/obj/modules/audio_processing/teamtalk.lib
      IMPORTED_LOCATION ${WEBRTC_INSTALL_ROOT}/lib/release/obj/modules/audio_processing/teamtalk.lib)
  else()
    add_library(webrtc STATIC IMPORTED GLOBAL)
    if (TOOLCHAIN_BUILD_EXTERNALPROJECTS)
      add_dependencies(webrtc webrtc-src)
    endif()
    target_include_directories (webrtc INTERFACE
      ${WEBRTC_INSTALL_ROOT}/include
      ${WEBRTC_INSTALL_ROOT}/include/third_party/abseil-cpp)
    set_target_properties(webrtc PROPERTIES
      IMPORTED_LOCATION_DEBUG ${WEBRTC_INSTALL_ROOT}/lib/debug/obj/modules/audio_processing/teamtalk.lib
      IMPORTED_LOCATION ${WEBRTC_INSTALL_ROOT}/lib/release/obj/modules/audio_processing/teamtalk.lib)
  endif()

else()

  if (IS_ABSOLUTE ${TOOLCHAIN_INSTALL_PREFIX_WEBRTC})
    set (WEBRTC_INSTALL_ROOT ${TOOLCHAIN_INSTALL_PREFIX_WEBRTC})
  else()
    set (WEBRTC_INSTALL_ROOT ${CMAKE_CURRENT_BINARY_DIR}/${TOOLCHAIN_INSTALL_PREFIX_WEBRTC})
  endif()

  if (${CMAKE_SYSTEM_NAME} MATCHES "iOS")
    if ("armv7" STREQUAL "${CMAKE_OSX_ARCHITECTURES}")
      set (WEBRTC_ARCH arm)
      set (WEBRTC_TARGET_ENV device)
    elseif ("arm64" STREQUAL "${CMAKE_OSX_ARCHITECTURES}")
      set (WEBRTC_ARCH arm64)
      if (TEAMTALK_IOS_SIMULATOR)
        set (WEBRTC_TARGET_ENV simulator)
      else()
        set (WEBRTC_TARGET_ENV device)
      endif()
    elseif ("i386" STREQUAL "${CMAKE_OSX_ARCHITECTURES}")
      set (WEBRTC_ARCH x86)
      set (WEBRTC_TARGET_ENV simulator)
    elseif ("x86_64" STREQUAL "${CMAKE_OSX_ARCHITECTURES}")
      set (WEBRTC_ARCH x64)
      set (WEBRTC_TARGET_ENV simulator)
    else()
      message(WARNING "Unknown iOS architecture")
    endif()

    configure_file(${CMAKE_CURRENT_LIST_DIR}/args.gn_ios ${WEBRTC_INSTALL_ROOT}/args.gn @ONLY)

  elseif(${CMAKE_SYSTEM_NAME} MATCHES "Android")
    if ("armeabi-v7a" STREQUAL "${ANDROID_ABI}")
      set (WEBRTC_ARCH arm)
    elseif ("arm64-v8a" STREQUAL "${ANDROID_ABI}")
      set (WEBRTC_ARCH arm64)
    elseif ("x86" STREQUAL "${ANDROID_ABI}")
      set (WEBRTC_ARCH x86)
    elseif ("x86_64" STREQUAL "${ANDROID_ABI}")
      set (WEBRTC_ARCH x64)
    else()
      message(WARNING "Unknown Android architecture")
    endif()

    configure_file(${CMAKE_CURRENT_LIST_DIR}/args.gn_android ${WEBRTC_INSTALL_ROOT}/args.gn @ONLY)

  elseif (${CMAKE_SYSTEM_NAME} MATCHES "Darwin")
    set (WEBRTC_ARCH x64)
    configure_file(${CMAKE_CURRENT_LIST_DIR}/args.gn_mac ${WEBRTC_INSTALL_ROOT}-intel/args.gn @ONLY)
    set (WEBRTC_ARCH arm64)
    configure_file(${CMAKE_CURRENT_LIST_DIR}/args.gn_mac ${WEBRTC_INSTALL_ROOT}-arm64/args.gn @ONLY)

  elseif (${CMAKE_SYSTEM_NAME} MATCHES "Linux")
    configure_file(${CMAKE_CURRENT_LIST_DIR}/args.gn_linux ${WEBRTC_INSTALL_ROOT}/args.gn @ONLY)

  else()
      message(WARNING "Unknown platform for WebRTC")
  endif()

  if (TOOLCHAIN_BUILD_EXTERNALPROJECTS)

    if (${CMAKE_SYSTEM_NAME} MATCHES "iOS")
      ExternalProject_Add(webrtc-src
        SOURCE_DIR        ${WEBRTC_SOURCE_ROOT}
        INSTALL_DIR       ${WEBRTC_INSTALL_ROOT}
        CONFIGURE_COMMAND cd ${WEBRTC_SOURCE_ROOT} && gn gen <INSTALL_DIR>
        BUILD_COMMAND     ninja ${TOOLCHAIN_BUILD_MAKEJOBS} -C <INSTALL_DIR> teamtalk
        INSTALL_COMMAND   cd ${WEBRTC_SOURCE_ROOT} && mkdir -p <INSTALL_DIR>/include
        COMMAND           cd ${WEBRTC_SOURCE_ROOT} && find . -type f -name "*.h" -exec ditto \{\} <INSTALL_DIR>/include/\{\} \$<SEMICOLON>
        COMMAND           cd ${WEBRTC_SOURCE_ROOT} && find . -type f -name "*.inc" -exec ditto \{\} <INSTALL_DIR>/include/\{\} \$<SEMICOLON>
        BUILD_BYPRODUCTS  <INSTALL_DIR>/obj/modules/audio_processing/libteamtalk.a
        )
    elseif(${CMAKE_SYSTEM_NAME} MATCHES "Android")
      ExternalProject_Add(webrtc-src
        SOURCE_DIR        ${WEBRTC_SOURCE_ROOT}
        INSTALL_DIR       ${WEBRTC_INSTALL_ROOT}
        CONFIGURE_COMMAND cd ${WEBRTC_SOURCE_ROOT} && gn gen <INSTALL_DIR>
        BUILD_COMMAND     ninja ${TOOLCHAIN_BUILD_MAKEJOBS} -C <INSTALL_DIR> teamtalk
        INSTALL_COMMAND   cd ${WEBRTC_SOURCE_ROOT} && mkdir -p <INSTALL_DIR>/include
        COMMAND           cd ${WEBRTC_SOURCE_ROOT} && find . -type f -name "*.h" -exec cp --parents \{\} <INSTALL_DIR>/include/ \$<SEMICOLON>
        COMMAND           cd ${WEBRTC_SOURCE_ROOT} && find . -type f -name "*.inc" -exec cp -r --parents \{\} <INSTALL_DIR>/include/ \$<SEMICOLON>
        BUILD_BYPRODUCTS  <INSTALL_DIR>/obj/modules/audio_processing/libteamtalk.a
        )
    elseif (${CMAKE_SYSTEM_NAME} MATCHES "Darwin")
      ExternalProject_Add(webrtc-arm64-src
        SOURCE_DIR        ${WEBRTC_SOURCE_ROOT}
        INSTALL_DIR       ${WEBRTC_INSTALL_ROOT}-arm64
        CONFIGURE_COMMAND cd ${WEBRTC_SOURCE_ROOT} && gn gen <INSTALL_DIR>
        BUILD_COMMAND     ninja ${TOOLCHAIN_BUILD_MAKEJOBS} -C <INSTALL_DIR> teamtalk
        INSTALL_COMMAND   cd ${WEBRTC_SOURCE_ROOT} && mkdir -p <INSTALL_DIR>/include
        COMMAND           cd ${WEBRTC_SOURCE_ROOT} && find . -type f -name "*.h" -exec ditto \{\} <INSTALL_DIR>/include/\{\} \$<SEMICOLON>
        COMMAND           cd ${WEBRTC_SOURCE_ROOT} && find . -type f -name "*.inc" -exec ditto \{\} <INSTALL_DIR>/include/\{\} \$<SEMICOLON>
        BUILD_BYPRODUCTS  <INSTALL_DIR>/obj/modules/audio_processing/libteamtalk.a
        )
      ExternalProject_Add(webrtc-intel-src
        SOURCE_DIR        ${WEBRTC_SOURCE_ROOT}
        INSTALL_DIR       ${WEBRTC_INSTALL_ROOT}-intel
        CONFIGURE_COMMAND cd ${WEBRTC_SOURCE_ROOT} && gn gen <INSTALL_DIR>
        BUILD_COMMAND     ninja ${TOOLCHAIN_BUILD_MAKEJOBS} -C <INSTALL_DIR> teamtalk
        INSTALL_COMMAND   cd ${WEBRTC_SOURCE_ROOT} && mkdir -p <INSTALL_DIR>/include
        COMMAND           cd ${WEBRTC_SOURCE_ROOT} && find . -type f -name "*.h" -exec ditto \{\} <INSTALL_DIR>/include/\{\} \$<SEMICOLON>
        COMMAND           cd ${WEBRTC_SOURCE_ROOT} && find . -type f -name "*.inc" -exec ditto \{\} <INSTALL_DIR>/include/\{\} \$<SEMICOLON>
        BUILD_BYPRODUCTS  <INSTALL_DIR>/obj/modules/audio_processing/libteamtalk.a
        DEPENDS webrtc-arm64-src
        )

      # Use 'lipo' to create universal binary
      file(MAKE_DIRECTORY ${WEBRTC_INSTALL_ROOT}/include)
      add_custom_command (OUTPUT ${WEBRTC_INSTALL_ROOT}/obj/modules/audio_processing/libteamtalk.a
        COMMAND lipo -create ${WEBRTC_INSTALL_ROOT}-arm64/obj/modules/audio_processing/libteamtalk.a
                ${WEBRTC_INSTALL_ROOT}-intel/obj/modules/audio_processing/libteamtalk.a
                -output ${WEBRTC_INSTALL_ROOT}/obj/modules/audio_processing/libteamtalk.a
        COMMAND ${CMAKE_COMMAND} -E copy_directory ${WEBRTC_INSTALL_ROOT}-intel/include ${WEBRTC_INSTALL_ROOT}/include
        WORKING_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}
        COMMENT "Generating universal WebRTC binaries"
        DEPENDS webrtc-intel-src webrtc-arm64-src)

      add_custom_target (webrtc-src DEPENDS ${WEBRTC_INSTALL_ROOT}/obj/modules/audio_processing/libteamtalk.a)

    elseif (${CMAKE_SYSTEM_NAME} MATCHES "Linux")
      ExternalProject_Add(webrtc-src
        SOURCE_DIR        ${WEBRTC_SOURCE_ROOT}
        INSTALL_DIR       ${WEBRTC_INSTALL_ROOT}
        CONFIGURE_COMMAND cd ${WEBRTC_SOURCE_ROOT} && gn gen <INSTALL_DIR>
        BUILD_COMMAND     ninja ${TOOLCHAIN_BUILD_MAKEJOBS} -C <INSTALL_DIR> teamtalk
        INSTALL_COMMAND   cd ${WEBRTC_SOURCE_ROOT} && mkdir -p <INSTALL_DIR>/include
        COMMAND           cd ${WEBRTC_SOURCE_ROOT} && find . -type f -name "*.h" -exec cp --parents \{\} <INSTALL_DIR>/include/ \$<SEMICOLON>
        COMMAND           cd ${WEBRTC_SOURCE_ROOT} && find . -type f -name "*.inc" -exec cp -r --parents \{\} <INSTALL_DIR>/include/ \$<SEMICOLON>
        BUILD_BYPRODUCTS  <INSTALL_DIR>/obj/modules/audio_processing/libteamtalk.a
        )
    else()
      message(WARNING "Unknown platform. No target make for webrtc-src")
    endif()

    file(MAKE_DIRECTORY ${WEBRTC_INSTALL_ROOT}/include)
    file(MAKE_DIRECTORY ${WEBRTC_INSTALL_ROOT}/include/third_party/abseil-cpp)
  endif()

  add_library(webrtc STATIC IMPORTED GLOBAL)
  if (TOOLCHAIN_BUILD_EXTERNALPROJECTS)
    add_dependencies(webrtc webrtc-src)
  endif()

  target_include_directories (webrtc INTERFACE
    ${WEBRTC_INSTALL_ROOT}/include
    ${WEBRTC_INSTALL_ROOT}/include/third_party/abseil-cpp)
  set_target_properties(webrtc PROPERTIES
    IMPORTED_LOCATION ${WEBRTC_INSTALL_ROOT}/obj/modules/audio_processing/libteamtalk.a)

  # $ find webrtc/obj/ -name *.a -exec nm -A -C {} \; | grep webrtc::rnn_vad::RnnBasedVad::RnnBasedVad
endif()
