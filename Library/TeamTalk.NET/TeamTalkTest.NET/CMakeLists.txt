project (TeamTalk5Test.NET)

enable_language (CSharp)

if (MSVC)
  add_library (TeamTalk5Test.NET SHARED TeamTalkTest.cs Properties/AssemblyInfo.cs)
  set_property (TARGET TeamTalk5Test.NET PROPERTY VS_DOTNET_REFERENCES
    "Microsoft.VisualStudio.QualityTools.UnitTestFramework"
    "System" "System.Core" "System.Drawing")
  set_property(TARGET TeamTalk5Test.NET PROPERTY VS_DEBUGGER_WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/../../../Library/TeamTalk_DLL")
  target_link_libraries (TeamTalk5Test.NET TeamTalk5.NET)
endif()
