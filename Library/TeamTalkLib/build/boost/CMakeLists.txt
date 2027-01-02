project(Boost)

include(ExternalProject)

##################################################
# Boost
##################################################

set (TOOLCHAIN_INSTALL_PREFIX_BOOST ${TOOLCHAIN_INSTALL_PREFIX}/boost)

# Boost libraries needed to replace ACE functionality:
# - system: error codes and system interfaces
# - thread: threading primitives
# - chrono: time utilities
# - date_time: date/time parsing
# - regex: regular expressions
# - filesystem: file system operations
# - asio: async networking (header-only but needs system/thread)
set (BOOST_LIBS system thread chrono date_time regex filesystem)

if (MSVC)

  file(TO_NATIVE_PATH ${TOOLCHAIN_INSTALL_PREFIX_BOOST} TOOLCHAIN_INSTALL_PREFIX_BOOST_NATIVE)

  if (TOOLCHAIN_BUILD_EXTERNALPROJECTS)

    if (${CMAKE_SIZEOF_VOID_P} EQUAL 8)
      set (BOOST_ADDRESS_MODEL 64)
    else()
      set (BOOST_ADDRESS_MODEL 32)
    endif()

    ExternalProject_Add(boost-src
      GIT_REPOSITORY    https://github.com/boostorg/boost.git
      GIT_TAG           boost-1.84.0
      GIT_SUBMODULES_RECURSE TRUE
      GIT_SHALLOW       TRUE
      UPDATE_COMMAND    ""
      PATCH_COMMAND     git reset --hard
      COMMAND           git clean -ffdx
      PREFIX            ${TOOLCHAIN_BUILD_PREFIX}/boost
      CONFIGURE_COMMAND ""
      BUILD_IN_SOURCE   TRUE
      BUILD_COMMAND     bootstrap.bat
      COMMAND           b2 address-model=${BOOST_ADDRESS_MODEL} link=static runtime-link=static threading=multi variant=debug,release --with-system --with-thread --with-chrono --with-date_time --with-regex --with-filesystem --prefix=<INSTALL_DIR> install
      INSTALL_DIR       ${TOOLCHAIN_INSTALL_PREFIX_BOOST}
      INSTALL_COMMAND   ""
      BUILD_BYPRODUCTS  <INSTALL_DIR>/lib/libboost_system-vc143-mt-sgd-x64-1_84.lib
                        <INSTALL_DIR>/lib/libboost_system-vc143-mt-s-x64-1_84.lib
                        <INSTALL_DIR>/lib/libboost_thread-vc143-mt-sgd-x64-1_84.lib
                        <INSTALL_DIR>/lib/libboost_thread-vc143-mt-s-x64-1_84.lib
      )
    ExternalProject_Get_Property(boost-src INSTALL_DIR)
    file(MAKE_DIRECTORY ${INSTALL_DIR}/include)
  else()
    set (INSTALL_DIR ${TOOLCHAIN_INSTALL_PREFIX_BOOST})
  endif(TOOLCHAIN_BUILD_EXTERNALPROJECTS)

  add_library(boost STATIC IMPORTED GLOBAL)
  if (TOOLCHAIN_BUILD_EXTERNALPROJECTS)
    add_dependencies(boost boost-src)
  endif()
  target_include_directories (boost INTERFACE ${INSTALL_DIR}/include)

elseif (${CMAKE_SYSTEM_NAME} MATCHES "Darwin")

  if (TOOLCHAIN_BUILD_EXTERNALPROJECTS)
    string (REPLACE ";" ";" ARCHS "${CMAKE_OSX_ARCHITECTURES}")
    set (BOOST_CXXFLAGS "-mmacosx-version-min=${CMAKE_OSX_DEPLOYMENT_TARGET}")
    foreach(arch IN LISTS CMAKE_OSX_ARCHITECTURES)
      set (BOOST_CXXFLAGS "${BOOST_CXXFLAGS} -arch ${arch}")
    endforeach()

    ExternalProject_Add(boost-src
      GIT_REPOSITORY    https://github.com/boostorg/boost.git
      GIT_TAG           boost-1.84.0
      GIT_SUBMODULES_RECURSE TRUE
      GIT_SHALLOW       TRUE
      UPDATE_COMMAND    ""
      PATCH_COMMAND     git reset --hard
      COMMAND           git clean -ffdx
      INSTALL_DIR       ${TOOLCHAIN_INSTALL_PREFIX_BOOST}
      PREFIX            ${TOOLCHAIN_BUILD_PREFIX}/boost
      CONFIGURE_COMMAND ""
      BUILD_IN_SOURCE   TRUE
      BUILD_COMMAND     ./bootstrap.sh
      COMMAND           ./b2 cxxflags=${BOOST_CXXFLAGS} linkflags=${BOOST_CXXFLAGS} link=static threading=multi variant=release --with-system --with-thread --with-chrono --with-date_time --with-regex --with-filesystem --prefix=<INSTALL_DIR> install
      INSTALL_COMMAND   ""
      BUILD_BYPRODUCTS  <INSTALL_DIR>/lib/libboost_system.a
                        <INSTALL_DIR>/lib/libboost_thread.a
                        <INSTALL_DIR>/lib/libboost_chrono.a
                        <INSTALL_DIR>/lib/libboost_date_time.a
                        <INSTALL_DIR>/lib/libboost_regex.a
                        <INSTALL_DIR>/lib/libboost_filesystem.a
      )
    ExternalProject_Get_Property(boost-src INSTALL_DIR)
    file(MAKE_DIRECTORY ${INSTALL_DIR}/include)
  else()
    set (INSTALL_DIR ${TOOLCHAIN_INSTALL_PREFIX_BOOST})
  endif(TOOLCHAIN_BUILD_EXTERNALPROJECTS)

  add_library(boost STATIC IMPORTED GLOBAL)
  if (TOOLCHAIN_BUILD_EXTERNALPROJECTS)
    add_dependencies(boost boost-src)
  endif()
  target_include_directories (boost INTERFACE ${INSTALL_DIR}/include)

elseif (${CMAKE_SYSTEM_NAME} MATCHES "iOS")

  if (TEAMTALK_IOS_SIMULATOR)
    set (BOOST_IOS_FLAGS "-mios-simulator-version-min=${CMAKE_OSX_DEPLOYMENT_TARGET}")
  else()
    set (BOOST_IOS_FLAGS "-fembed-bitcode -miphoneos-version-min=${CMAKE_OSX_DEPLOYMENT_TARGET}")
  endif()

  if (TOOLCHAIN_BUILD_EXTERNALPROJECTS)
    ExternalProject_Add(boost-src
      GIT_REPOSITORY    https://github.com/boostorg/boost.git
      GIT_TAG           boost-1.84.0
      GIT_SUBMODULES_RECURSE TRUE
      GIT_SHALLOW       TRUE
      PATCH_COMMAND     git reset --hard
      COMMAND           git clean -ffdx
      INSTALL_DIR       ${TOOLCHAIN_INSTALL_PREFIX_BOOST}
      UPDATE_COMMAND    ""
      PREFIX            ${TOOLCHAIN_BUILD_PREFIX}/boost
      CONFIGURE_COMMAND ""
      BUILD_IN_SOURCE   TRUE
      BUILD_COMMAND     ./bootstrap.sh
      COMMAND           ./b2 cxxflags=${BOOST_IOS_FLAGS} linkflags=${BOOST_IOS_FLAGS} architecture=arm abi=aapcs binary-format=mach-o address-model=32_64 link=static threading=multi variant=release --with-system --with-thread --with-chrono --with-date_time --with-regex --with-filesystem --prefix=<INSTALL_DIR> install
      INSTALL_COMMAND   ""
      BUILD_BYPRODUCTS  <INSTALL_DIR>/lib/libboost_system.a
                        <INSTALL_DIR>/lib/libboost_thread.a
                        <INSTALL_DIR>/lib/libboost_chrono.a
                        <INSTALL_DIR>/lib/libboost_date_time.a
                        <INSTALL_DIR>/lib/libboost_regex.a
                        <INSTALL_DIR>/lib/libboost_filesystem.a
      )
    ExternalProject_Get_Property(boost-src INSTALL_DIR)
    file(MAKE_DIRECTORY ${INSTALL_DIR}/include)
  else()
    set (INSTALL_DIR ${TOOLCHAIN_INSTALL_PREFIX_BOOST})
  endif(TOOLCHAIN_BUILD_EXTERNALPROJECTS)

  add_library(boost STATIC IMPORTED GLOBAL)
  if (TOOLCHAIN_BUILD_EXTERNALPROJECTS)
    add_dependencies(boost boost-src)
  endif()
  target_include_directories (boost INTERFACE ${INSTALL_DIR}/include)

elseif (${CMAKE_SYSTEM_NAME} MATCHES "Linux")

  if (TOOLCHAIN_BUILD_EXTERNALPROJECTS)
    ExternalProject_Add(boost-src
      GIT_REPOSITORY    https://github.com/boostorg/boost.git
      GIT_TAG           boost-1.84.0
      GIT_SUBMODULES_RECURSE TRUE
      GIT_SHALLOW       TRUE
      INSTALL_DIR       ${TOOLCHAIN_INSTALL_PREFIX_BOOST}
      UPDATE_COMMAND    ""
      PATCH_COMMAND     git reset --hard
      COMMAND           git clean -ffdx
      PREFIX            ${TOOLCHAIN_BUILD_PREFIX}/boost
      CONFIGURE_COMMAND ""
      BUILD_IN_SOURCE   TRUE
      BUILD_COMMAND     ./bootstrap.sh
      COMMAND           ./b2 cxxflags=-fPIC linkflags=-fPIC link=static threading=multi variant=release --with-system --with-thread --with-chrono --with-date_time --with-regex --with-filesystem --prefix=<INSTALL_DIR> install
      INSTALL_COMMAND   ""
      BUILD_BYPRODUCTS  <INSTALL_DIR>/lib/libboost_system.a
                        <INSTALL_DIR>/lib/libboost_thread.a
                        <INSTALL_DIR>/lib/libboost_chrono.a
                        <INSTALL_DIR>/lib/libboost_date_time.a
                        <INSTALL_DIR>/lib/libboost_regex.a
                        <INSTALL_DIR>/lib/libboost_filesystem.a
      )
    ExternalProject_Get_Property(boost-src INSTALL_DIR)
    file(MAKE_DIRECTORY ${INSTALL_DIR}/include)
  else()
    set (INSTALL_DIR ${TOOLCHAIN_INSTALL_PREFIX_BOOST})
  endif(TOOLCHAIN_BUILD_EXTERNALPROJECTS)

  add_library(boost STATIC IMPORTED GLOBAL)
  if (TOOLCHAIN_BUILD_EXTERNALPROJECTS)
    add_dependencies(boost boost-src)
  endif()
  target_include_directories (boost INTERFACE ${INSTALL_DIR}/include)

elseif (${CMAKE_SYSTEM_NAME} MATCHES "Android")

  if (TOOLCHAIN_BUILD_EXTERNALPROJECTS)
    ExternalProject_Add(boost-src
      GIT_REPOSITORY    https://github.com/boostorg/boost.git
      GIT_TAG           boost-1.84.0
      GIT_SUBMODULES_RECURSE TRUE
      GIT_SHALLOW       TRUE
      INSTALL_DIR       ${TOOLCHAIN_INSTALL_PREFIX_BOOST}
      UPDATE_COMMAND    ""
      PATCH_COMMAND     git reset --hard
      COMMAND           git clean -ffdx
      PREFIX            ${TOOLCHAIN_BUILD_PREFIX}/boost
      CONFIGURE_COMMAND ""
      BUILD_IN_SOURCE   TRUE
      BUILD_COMMAND     ./bootstrap.sh
      COMMAND           ./b2 cxxflags=-fPIC linkflags=-fPIC link=static threading=multi variant=release --with-system --with-thread --with-chrono --with-date_time --with-regex --with-filesystem --prefix=<INSTALL_DIR> install
      INSTALL_COMMAND   ""
      BUILD_BYPRODUCTS  <INSTALL_DIR>/lib/libboost_system.a
                        <INSTALL_DIR>/lib/libboost_thread.a
                        <INSTALL_DIR>/lib/libboost_chrono.a
                        <INSTALL_DIR>/lib/libboost_date_time.a
                        <INSTALL_DIR>/lib/libboost_regex.a
                        <INSTALL_DIR>/lib/libboost_filesystem.a
      )
    ExternalProject_Get_Property(boost-src INSTALL_DIR)
    file(MAKE_DIRECTORY ${INSTALL_DIR}/include)
  else()
    set (INSTALL_DIR ${TOOLCHAIN_INSTALL_PREFIX_BOOST})
  endif(TOOLCHAIN_BUILD_EXTERNALPROJECTS)

  add_library(boost STATIC IMPORTED GLOBAL)
  if (TOOLCHAIN_BUILD_EXTERNALPROJECTS)
    add_dependencies(boost boost-src)
  endif()
  target_include_directories (boost INTERFACE ${INSTALL_DIR}/include)

endif()
