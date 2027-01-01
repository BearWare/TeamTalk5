if (TOOLCHAIN_BOOST)

  set (BOOST_LINK_FLAGS boost)
  set (BOOST_COMPILE_FLAGS "")

  if (${CMAKE_SYSTEM_NAME} MATCHES "Android")
    list (APPEND BOOST_COMPILE_FLAGS -DBOOST_ASIO_DISABLE_EPOLL -DBOOST_ASIO_DISABLE_KQUEUE)
  endif()

else()

  find_package(Boost REQUIRED COMPONENTS system thread chrono date_time regex filesystem)
  set (BOOST_LINK_FLAGS ${Boost_LIBRARIES})

endif()

if (${CMAKE_SYSTEM_NAME} MATCHES "Linux")
  list (APPEND BOOST_COMPILE_FLAGS -pthread)
  find_library (PTHREAD_LIBRARY pthread)
  list (APPEND BOOST_LINK_FLAGS ${PTHREAD_LIBRARY})
  find_library (DL_LIBRARY dl)
  list (APPEND BOOST_LINK_FLAGS ${DL_LIBRARY})
  find_library (RT_LIBRARY rt)
  list (APPEND BOOST_LINK_FLAGS ${RT_LIBRARY})
endif()

if (${CMAKE_SYSTEM_NAME} MATCHES "Android")
  find_library (LOG_LIBRARY log)
  list (APPEND BOOST_LINK_FLAGS ${LOG_LIBRARY})
endif()
