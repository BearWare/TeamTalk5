project (TeamTalkClients)

include (CMakeDependentOption)

option (BUILD_TEAMTALK_CLIENT_PRISM "Build TeamTalk clients with Prism screen reader support" ON)
if (BUILD_TEAMTALK_CLIENT_PRISM)
  add_subdirectory (Prism)
endif()

if (MSVC)

  cmake_dependent_option (BUILD_TEAMTALK_CLIENT_TEAMTALKCLASSIC "Build MFC TeamTalk 5 Classic for client example" ON "MSVC_IDE" OFF)
  if (BUILD_TEAMTALK_CLIENT_TEAMTALKCLASSIC)
    add_subdirectory (TeamTalkClassic)
  endif()

  if (CMAKE_CSharp_COMPILER)
    option (BUILD_TEAMTALK_CLIENT_TEAMTALKAPP_DOTNET "Build TeamTalkApp.NET C# client example" ON)
    if (BUILD_TEAMTALK_CLIENT_TEAMTALKAPP_DOTNET)
      add_subdirectory (TeamTalkApp.NET)
    endif()

    option (BUILD_TEAMTALK_CLIENT_TTSERVERLOG_DOTNET "Build ttserverlog.NET C# client example" ON)
    if (BUILD_TEAMTALK_CLIENT_TTSERVERLOG_DOTNET)
      add_subdirectory (ttserverlog.NET)
    endif()
  else()
    message(WARNING "No C# compiler detected. Skipping .NET client examples")
  endif()
endif()

option (BUILD_TEAMTALK_CLIENT_JSPAMBOT "Build TeamTalk Anti Spam Bot" ON)
if (BUILD_TEAMTALK_CLIENT_JSPAMBOT)
  add_subdirectory (jSpamBot)
endif()

option (BUILD_TEAMTALK_CLIENT_JTEAMTALK "Build TeamTalk Client for Java" ON)
if (BUILD_TEAMTALK_CLIENT_JTEAMTALK)
  add_subdirectory (jTeamTalk)
endif()

option (BUILD_TEAMTALK_CLIENT_QTTEAMTALK "Build Qt TeamTalk client example" ON)
if (BUILD_TEAMTALK_CLIENT_QTTEAMTALK)
  add_subdirectory (qtTeamTalk)
endif()

option (BUILD_TEAMTALK_CLIENT_TTSERVERLOG "Build ttserverlog C++ client example" ON)
if (BUILD_TEAMTALK_CLIENT_TTSERVERLOG)
  add_subdirectory (ttserverlog)
endif()
