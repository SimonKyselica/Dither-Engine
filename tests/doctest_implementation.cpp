// The working part of doctest, for programs that have their own main().
//
// It has its own file because on Windows it includes windows.h. That header and
// raylib.h both define names such as CloseWindow and Rectangle, so one file can
// never include both. The same rule applies to engine code.
#define DOCTEST_CONFIG_IMPLEMENT
#include <doctest/doctest.h>
