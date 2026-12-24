# Tests for AutoLayout Application

test_sources = [
  'AssetManagerTest.cpp',
  'ConsoleLoggerTest.cpp',
  'CorpusBenchmarkTest.cpp',
  'CorrectorTest.cpp',
  'CustomStringsLoaderTest.cpp',
  'DirectoryManagerTest.cpp',
  'EstimatorAndShadowTest.cpp',
  'FileReaderTest.cpp',
  'FileWriterTest.cpp',
  'FsmKillSwitchUndoTest.cpp',
  'GuardAndEgressTest.cpp',
  'JsonSerializerTest.cpp',
  'LayoutMapCzenglishTest.cpp',
  'LibraryTest.cpp',
  'PathResolverTest.cpp',
  'PlatformAndFactoryTest.cpp',
  'ProtocolContractsTest.cpp',
  'StringFormatterTest.cpp',
  'Win32AdapterTest.cpp',
]

foreach test_source : test_sources
  test_name = test_source.split('.')[0]
  
  test_exe = executable(test_name,
    test_source,
    include_directories: [inc_dirs, src_inc_dirs],
    dependencies: [lib_dep, gtest_dep, gtest_main_dep],
    cpp_args: ['-DAUTO_LAYOUT_SOURCE_DIR="@0@"'.format(meson.project_source_root())],
  )
  
  test(test_name, test_exe)
endforeach

# CLI application smoke tests
test('ApplicationHelpSmokeTest', app_exe, args: ['--help'])
test('ApplicationRunSmokeTest', app_exe, workdir: meson.project_build_root())
