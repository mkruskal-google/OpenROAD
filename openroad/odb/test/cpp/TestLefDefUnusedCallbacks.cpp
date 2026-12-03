// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) 2026, The OpenROAD Authors

#include <cstdio>
#include <fstream>
#include <map>
#include <memory>
#include <sstream>
#include <string>

#include "defiDefs.hpp"
#include "defrCallBacks.hpp"
#include "defrData.hpp"
#include "defrReader.hpp"
#include "defrSettings.hpp"
#include "gtest/gtest.h"
#include "lefiDefs.hpp"
#include "lefiMisc.hpp"
#include "lefrCallBacks.hpp"
#include "lefrReader.hpp"

namespace DefParser {
extern defrContext defContext;
extern int defyyparse(defrData* data);
}  // namespace DefParser

namespace odb {
namespace {

constexpr const char* kMinimalLef = R"(VERSION 5.8 ;
DIVIDERCHAR "/" ;
BUSBITCHARS "[]" ;
UNITS
  DATABASE MICRONS 1000 ;
END UNITS
MANUFACTURINGGRID 0.005 ;
FIXEDMASK ;
SITE CORE
  CLASS CORE ;
  SIZE 0.4 BY 2.0 ;
END CORE
LAYER M1
  TYPE ROUTING ;
  DIRECTION HORIZONTAL ;
  PITCH 0.2 ;
  WIDTH 0.1 ;
END M1
MACRO INV
  CLASS CORE ;
  FOREIGN INV 0 0 ;
  ORIGIN 0 0 ;
  SIZE 0.4 BY 2.0 ;
  SITE CORE ;
  PIN A
    DIRECTION INPUT ;
  END A
  OBS
    LAYER M1 ;
    RECT 0 0 0.1 0.1 ;
  END
END INV
END LIBRARY
)";

constexpr const char* kMinimalDef = R"(VERSION 5.8 ;
DIVIDERCHAR "/" ;
BUSBITCHARS "[]" ;
DESIGN top ;
UNITS DISTANCE MICRONS 1000 ;
DIEAREA ( 0 0 ) ( 1000 1000 ) ;
ROW r0 CORE 0 0 N DO 1 BY 1 STEP 10 0 ;
COMPONENTS 1 ;
  - u1 INV + PLACED ( 0 0 ) N ;
END COMPONENTS
NETS 1 ;
  - n1 ( u1 A ) + ROUTED M1 ( 0 0 ) ( 100 0 ) ;
END NETS
END DESIGN
)";

struct FileCloser
{
  void operator()(FILE* f) const
  {
    if (f != nullptr) {
      std::fclose(f);
    }
  }
};

using ScopedFile = std::unique_ptr<FILE, FileCloser>;

ScopedFile openFile(const std::string& path, const char* mode)
{
  return ScopedFile(std::fopen(path.c_str(), mode));
}

std::string writeTempFile(const std::string& suffix, const char* contents)
{
  const std::string path
      = testing::TempDir() + "/"
        + testing::UnitTest::GetInstance()->current_test_info()->name() + "_"
        + suffix;
  std::ofstream out(path);
  out << contents;
  out.close();
  return path;
}

std::string readFileToString(const std::string& path)
{
  std::ifstream in(path);
  std::ostringstream ss;
  ss << in.rdbuf();
  return ss.str();
}

struct LefRecordedState
{
  int site_count = 0;
  int library_end_count = 0;
  int version_num_count = 0;
  double version_num = 0.0;
  std::map<LefParser::lefrCallbackType_e, int> unused_counts;
  std::map<LefParser::lefrCallbackType_e, int> alt_unused_counts;
  std::map<LefParser::lefrCallbackType_e, bool> unused_had_nonnull_data;
  std::string version_str;
};

int lefSiteCallback(const LefParser::lefrCallbackType_e type,
                    LefParser::lefiSite* /*site*/,
                    LefParser::lefiUserData user_data)
{
  EXPECT_EQ(type, LefParser::lefrSiteCbkType);
  auto* state = static_cast<LefRecordedState*>(user_data);
  state->site_count++;
  return 0;
}

int lefLibraryEndCallback(const LefParser::lefrCallbackType_e type,
                          void* /*data*/,
                          LefParser::lefiUserData user_data)
{
  EXPECT_EQ(type, LefParser::lefrLibraryEndCbkType);
  auto* state = static_cast<LefRecordedState*>(user_data);
  state->library_end_count++;
  return 0;
}

int lefVersionNumCallback(const LefParser::lefrCallbackType_e type,
                          const double version,
                          LefParser::lefiUserData user_data)
{
  EXPECT_EQ(type, LefParser::lefrVersionCbkType);
  auto* state = static_cast<LefRecordedState*>(user_data);
  state->version_num_count++;
  state->version_num = version;
  return 0;
}

int lefCustomUnusedCallback(const LefParser::lefrCallbackType_e type,
                            void* data,
                            LefParser::lefiUserData user_data)
{
  auto* state = static_cast<LefRecordedState*>(user_data);
  state->unused_counts[type]++;
  state->unused_had_nonnull_data[type] = (data != nullptr);
  if (type == LefParser::lefrVersionStrCbkType && data != nullptr) {
    state->version_str = static_cast<const char*>(data);
  }
  return 0;
}

int lefAlternateUnusedCallback(const LefParser::lefrCallbackType_e type,
                               void* /*data*/,
                               LefParser::lefiUserData user_data)
{
  auto* state = static_cast<LefRecordedState*>(user_data);
  state->alt_unused_counts[type]++;
  return 0;
}

struct DefRecordedState
{
  int design_count = 0;
  int design_end_count = 0;
  int version_num_count = 0;
  double version_num = 0.0;
  std::map<DefParser::defrCallbackType_e, int> unused_counts;
  std::map<DefParser::defrCallbackType_e, int> alt_unused_counts;
  std::map<DefParser::defrCallbackType_e, bool> unused_had_nonnull_data;
  std::string version_str;
};

int defDesignCallback(const DefParser::defrCallbackType_e type,
                      const char* /*name*/,
                      DefParser::defiUserData user_data)
{
  EXPECT_EQ(type, DefParser::defrDesignStartCbkType);
  auto* state = static_cast<DefRecordedState*>(user_data);
  state->design_count++;
  return 0;
}

int defDesignEndCallback(const DefParser::defrCallbackType_e type,
                         void* /*data*/,
                         DefParser::defiUserData user_data)
{
  EXPECT_EQ(type, DefParser::defrDesignEndCbkType);
  auto* state = static_cast<DefRecordedState*>(user_data);
  state->design_end_count++;
  return 0;
}

int defVersionNumCallback(const DefParser::defrCallbackType_e type,
                          const double version,
                          DefParser::defiUserData user_data)
{
  EXPECT_EQ(type, DefParser::defrVersionCbkType);
  auto* state = static_cast<DefRecordedState*>(user_data);
  state->version_num_count++;
  state->version_num = version;
  return 0;
}

int defCustomUnusedCallback(const DefParser::defrCallbackType_e type,
                            void* data,
                            DefParser::defiUserData user_data)
{
  auto* state = static_cast<DefRecordedState*>(user_data);
  state->unused_counts[type]++;
  state->unused_had_nonnull_data[type] = (data != nullptr);
  if (type == DefParser::defrVersionStrCbkType && data != nullptr) {
    state->version_str = static_cast<const char*>(data);
  }
  return 0;
}

int defAlternateUnusedCallback(const DefParser::defrCallbackType_e type,
                               void* /*data*/,
                               DefParser::defiUserData user_data)
{
  auto* state = static_cast<DefRecordedState*>(user_data);
  state->alt_unused_counts[type]++;
  return 0;
}

TEST(LefDefUnusedCallbacks, LefRegisterUnusedCallbacks)
{
  const std::string lef_path = writeTempFile("input.lef", kMinimalLef);
  const std::string log_path = writeTempFile("unused.log", "");

  LefParser::lefrClear();
  ASSERT_EQ(LefParser::lefrInitSession(1), 0);

  LefRecordedState state;
  LefParser::lefrSetSiteCbk(lefSiteCallback);
  LefParser::lefrSetRegisterUnusedCallbacks();

  ScopedFile f = openFile(lef_path, "r");
  ASSERT_NE(f, nullptr);
  const int status = LefParser::lefrRead(f.get(), lef_path.c_str(), &state);
  f.reset();
  EXPECT_EQ(status, 0);
  EXPECT_EQ(state.site_count, 1);

  ScopedFile log = openFile(log_path, "w");
  ASSERT_NE(log, nullptr);
  LefParser::lefrPrintUnusedCallbacks(log.get());
  log.reset();

  const std::string report = readFileToString(log_path);
  EXPECT_NE(report.find("Layer 1"), std::string::npos) << report;
  EXPECT_NE(report.find("Macro 1"), std::string::npos) << report;
  EXPECT_NE(report.find("Pin 1"), std::string::npos) << report;
  EXPECT_NE(report.find("Obstruction 1"), std::string::npos) << report;
  EXPECT_NE(report.find("Units 1"), std::string::npos) << report;
  EXPECT_NE(report.find("Manufacturing 1"), std::string::npos) << report;
  EXPECT_NE(report.find("FixedMask 1"), std::string::npos) << report;
  EXPECT_NE(report.find("LibraryEnd 1"), std::string::npos) << report;
  EXPECT_EQ(report.find("Site 1"), std::string::npos) << report;

  LefParser::lefrClear();
}

TEST(LefDefUnusedCallbacks, LefSetUnusedCallbacksCustomAndClear)
{
  const std::string lef_path = writeTempFile("input.lef", kMinimalLef);

  LefParser::lefrClear();
  ASSERT_EQ(LefParser::lefrInitSession(1), 0);

  LefRecordedState state;
  LefParser::lefrSetSiteCbk(lefSiteCallback);
  LefParser::lefrSetLibraryEndCbk(lefLibraryEndCallback);
  LefParser::lefrSetPropBeginCbk(lefCustomUnusedCallback);
  LefParser::lefrSetUnusedCallbacks(lefCustomUnusedCallback);
  LefParser::lefrUnsetLayerCbk();

  ScopedFile f = openFile(lef_path, "r");
  ASSERT_NE(f, nullptr);
  ASSERT_EQ(LefParser::lefrRead(f.get(), lef_path.c_str(), &state), 0);
  f.reset();

  EXPECT_EQ(state.site_count, 1);
  EXPECT_EQ(state.library_end_count, 1);
  EXPECT_EQ(state.version_str, "5.8");
  EXPECT_EQ(state.unused_counts[LefParser::lefrLayerCbkType], 0);
  EXPECT_EQ(state.unused_counts[LefParser::lefrMacroCbkType], 1);
  EXPECT_EQ(state.unused_counts[LefParser::lefrMacroSiteCbkType], 1);
  EXPECT_EQ(state.unused_counts[LefParser::lefrMacroForeignCbkType], 1);
  EXPECT_EQ(state.unused_counts[LefParser::lefrMacroOriginCbkType], 1);
  EXPECT_EQ(state.unused_counts[LefParser::lefrMacroSizeCbkType], 1);
  EXPECT_EQ(state.unused_counts[LefParser::lefrManufacturingCbkType], 1);
  EXPECT_EQ(state.unused_counts[LefParser::lefrFixedMaskCbkType], 1);
  EXPECT_EQ(state.unused_counts[LefParser::lefrLibraryEndCbkType], 0);

  // Pointer arguments forward non-null pointers; value arguments pass nullptr.
  EXPECT_TRUE(state.unused_had_nonnull_data[LefParser::lefrVersionStrCbkType]);
  EXPECT_TRUE(state.unused_had_nonnull_data[LefParser::lefrMacroCbkType]);
  EXPECT_TRUE(state.unused_had_nonnull_data[LefParser::lefrMacroSiteCbkType]);
  EXPECT_TRUE(
      state.unused_had_nonnull_data[LefParser::lefrMacroForeignCbkType]);
  EXPECT_FALSE(
      state.unused_had_nonnull_data[LefParser::lefrManufacturingCbkType]);
  EXPECT_FALSE(state.unused_had_nonnull_data[LefParser::lefrFixedMaskCbkType]);
  EXPECT_FALSE(
      state.unused_had_nonnull_data[LefParser::lefrMacroOriginCbkType]);
  EXPECT_FALSE(state.unused_had_nonnull_data[LefParser::lefrMacroSizeCbkType]);

  // Replacing the active unused callback switches dispatch to the new handler.
  LefParser::lefrSetUnusedCallbacks(lefAlternateUnusedCallback);
  LefRecordedState replaced_state;
  f = openFile(lef_path, "r");
  ASSERT_NE(f, nullptr);
  ASSERT_EQ(LefParser::lefrRead(f.get(), lef_path.c_str(), &replaced_state), 0);
  f.reset();

  EXPECT_EQ(replaced_state.site_count, 1);
  EXPECT_EQ(replaced_state.library_end_count, 1);
  EXPECT_TRUE(replaced_state.unused_counts.empty());
  EXPECT_EQ(replaced_state.alt_unused_counts[LefParser::lefrLayerCbkType], 1);
  EXPECT_EQ(replaced_state.alt_unused_counts[LefParser::lefrMacroCbkType], 1);

  // Passing nullptr clears unused callback adapters while keeping user
  // callbacks, even when a user void* callback shares the unused handler.
  LefParser::lefrSetUnusedCallbacks(nullptr);
  EXPECT_EQ(LefParser::lefCallbacks->MacroCbk, nullptr);
  EXPECT_EQ(LefParser::lefCallbacks->ManufacturingCbk, nullptr);
  EXPECT_EQ(LefParser::lefCallbacks->PropEndCbk, nullptr);
  EXPECT_EQ(LefParser::lefCallbacks->PropBeginCbk, lefCustomUnusedCallback);
  EXPECT_NE(LefParser::lefCallbacks->SiteCbk, nullptr);
  EXPECT_NE(LefParser::lefCallbacks->LibraryEndCbk, nullptr);

  LefRecordedState cleared_state;
  f = openFile(lef_path, "r");
  ASSERT_NE(f, nullptr);
  ASSERT_EQ(LefParser::lefrRead(f.get(), lef_path.c_str(), &cleared_state), 0);
  f.reset();

  EXPECT_EQ(cleared_state.site_count, 1);
  EXPECT_EQ(cleared_state.library_end_count, 1);
  EXPECT_TRUE(cleared_state.unused_counts.empty());
  EXPECT_TRUE(cleared_state.alt_unused_counts.empty());

  // Setting VersionCbk before SetUnusedCallbacks keeps VersionStrCbk null.
  LefParser::lefrUnsetCallbacks();
  LefParser::lefrSetVersionCbk(lefVersionNumCallback);
  LefParser::lefrSetUnusedCallbacks(lefCustomUnusedCallback);
  EXPECT_EQ(LefParser::lefCallbacks->VersionStrCbk, nullptr);
  EXPECT_EQ(LefParser::lefCallbacks->VersionCbk, lefVersionNumCallback);

  LefRecordedState version_state;
  f = openFile(lef_path, "r");
  ASSERT_NE(f, nullptr);
  ASSERT_EQ(LefParser::lefrRead(f.get(), lef_path.c_str(), &version_state), 0);
  f.reset();

  EXPECT_EQ(version_state.version_num_count, 1);
  EXPECT_DOUBLE_EQ(version_state.version_num, 5.8);
  EXPECT_EQ(version_state.unused_counts[LefParser::lefrVersionCbkType], 0);
  EXPECT_EQ(version_state.unused_counts[LefParser::lefrVersionStrCbkType], 0);

  LefParser::lefrClear();
}

TEST(LefDefUnusedCallbacks, DefRegisterUnusedCallbacks)
{
  const std::string def_path = writeTempFile("input.def", kMinimalDef);
  const std::string log_path = writeTempFile("unused.log", "");

  DefParser::defrClear();
  ASSERT_EQ(DefParser::defrInitSession(1), 0);

  DefRecordedState state;
  DefParser::defrSetDesignCbk(defDesignCallback);
  DefParser::defrSetRegisterUnusedCallbacks();

  ScopedFile f = openFile(def_path, "r");
  ASSERT_NE(f, nullptr);
  const int status = DefParser::defrRead(f.get(), def_path.c_str(), &state, 1);
  f.reset();
  EXPECT_EQ(status, 0);
  EXPECT_EQ(state.design_count, 1);

  ScopedFile log = openFile(log_path, "w");
  ASSERT_NE(log, nullptr);
  DefParser::defrPrintUnusedCallbacks(log.get());
  log.reset();

  const std::string report = readFileToString(log_path);
  EXPECT_NE(report.find("Units"), std::string::npos) << report;
  EXPECT_NE(report.find("DieArea"), std::string::npos) << report;
  EXPECT_NE(report.find("Row"), std::string::npos) << report;
  EXPECT_NE(report.find("Component"), std::string::npos) << report;
  EXPECT_NE(report.find("Net"), std::string::npos) << report;
  EXPECT_NE(report.find("Path"), std::string::npos) << report;
  EXPECT_NE(report.find("DesignEnd"), std::string::npos) << report;
  EXPECT_EQ(report.find("Design Start"), std::string::npos) << report;

  DefParser::defrClear();
}

TEST(LefDefUnusedCallbacks, DefSetUnusedCallbacksCustomAndClear)
{
  const std::string def_path = writeTempFile("input.def", kMinimalDef);

  DefParser::defrClear();
  ASSERT_EQ(DefParser::defrInitSession(1), 0);

  DefRecordedState state;
  DefParser::defrSetDesignCbk(defDesignCallback);
  DefParser::defrSetDesignEndCbk(defDesignEndCallback);
  DefParser::defrSetPropDefStartCbk(defCustomUnusedCallback);
  DefParser::defrSetUnusedCallbacks(defCustomUnusedCallback);
  DefParser::defrUnsetRowCbk();

  ScopedFile f = openFile(def_path, "r");
  ASSERT_NE(f, nullptr);
  ASSERT_EQ(DefParser::defrRead(f.get(), def_path.c_str(), &state, 1), 0);
  f.reset();

  EXPECT_EQ(state.design_count, 1);
  EXPECT_EQ(state.design_end_count, 1);
  EXPECT_EQ(state.version_str, "5.8");
  EXPECT_EQ(state.unused_counts[DefParser::defrRowCbkType], 0);
  EXPECT_EQ(state.unused_counts[DefParser::defrUnitsCbkType], 1);
  EXPECT_EQ(state.unused_counts[DefParser::defrDieAreaCbkType], 1);
  EXPECT_EQ(state.unused_counts[DefParser::defrComponentStartCbkType], 1);
  EXPECT_EQ(state.unused_counts[DefParser::defrComponentCbkType], 1);
  EXPECT_EQ(state.unused_counts[DefParser::defrComponentEndCbkType], 1);
  EXPECT_EQ(state.unused_counts[DefParser::defrNetCbkType], 1);
  EXPECT_EQ(state.unused_counts[DefParser::defrPathCbkType], 1);
  EXPECT_EQ(state.unused_counts[DefParser::defrDesignEndCbkType], 0);

  // Pointer arguments forward non-null pointers; value arguments pass nullptr.
  EXPECT_TRUE(state.unused_had_nonnull_data[DefParser::defrVersionStrCbkType]);
  EXPECT_TRUE(state.unused_had_nonnull_data[DefParser::defrDieAreaCbkType]);
  EXPECT_TRUE(state.unused_had_nonnull_data[DefParser::defrComponentCbkType]);
  EXPECT_TRUE(state.unused_had_nonnull_data[DefParser::defrPathCbkType]);
  EXPECT_FALSE(state.unused_had_nonnull_data[DefParser::defrUnitsCbkType]);
  EXPECT_FALSE(
      state.unused_had_nonnull_data[DefParser::defrComponentStartCbkType]);

  // Direct invocation through the stored function pointers must also be safe.
  DefRecordedState direct_state;
  ASSERT_NE(DefParser::defContext.callbacks->UnitsCbk, nullptr);
  ASSERT_NE(DefParser::defContext.callbacks->DividerCbk, nullptr);
  EXPECT_EQ(DefParser::defContext.callbacks->UnitsCbk(
                DefParser::defrUnitsCbkType, 1000.0, &direct_state),
            0);
  EXPECT_EQ(DefParser::defContext.callbacks->DividerCbk(
                DefParser::defrDividerCbkType, "/", &direct_state),
            0);
  EXPECT_EQ(direct_state.unused_counts[DefParser::defrUnitsCbkType], 1);
  EXPECT_FALSE(
      direct_state.unused_had_nonnull_data[DefParser::defrUnitsCbkType]);
  EXPECT_EQ(direct_state.unused_counts[DefParser::defrDividerCbkType], 1);
  EXPECT_TRUE(
      direct_state.unused_had_nonnull_data[DefParser::defrDividerCbkType]);

  // Replacing the active unused callback switches dispatch to the new handler.
  DefParser::defrSetUnusedCallbacks(defAlternateUnusedCallback);
  DefRecordedState replaced_state;
  f = openFile(def_path, "r");
  ASSERT_NE(f, nullptr);
  ASSERT_EQ(DefParser::defrRead(f.get(), def_path.c_str(), &replaced_state, 1),
            0);
  f.reset();

  EXPECT_EQ(replaced_state.design_count, 1);
  EXPECT_EQ(replaced_state.design_end_count, 1);
  EXPECT_TRUE(replaced_state.unused_counts.empty());
  EXPECT_EQ(replaced_state.alt_unused_counts[DefParser::defrRowCbkType], 1);
  EXPECT_EQ(replaced_state.alt_unused_counts[DefParser::defrUnitsCbkType], 1);

  // Passing nullptr clears unused callback adapters while keeping user
  // callbacks, even when a user void* callback shares the unused handler.
  DefParser::defrSetUnusedCallbacks(nullptr);
  EXPECT_EQ(DefParser::defContext.callbacks->UnitsCbk, nullptr);
  EXPECT_EQ(DefParser::defContext.callbacks->PropDefEndCbk, nullptr);
  EXPECT_EQ(DefParser::defContext.callbacks->PropDefStartCbk,
            defCustomUnusedCallback);
  EXPECT_NE(DefParser::defContext.callbacks->DesignCbk, nullptr);
  EXPECT_NE(DefParser::defContext.callbacks->DesignEndCbk, nullptr);

  DefRecordedState cleared_state;
  f = openFile(def_path, "r");
  ASSERT_NE(f, nullptr);
  ASSERT_EQ(DefParser::defrRead(f.get(), def_path.c_str(), &cleared_state, 1),
            0);
  f.reset();

  EXPECT_EQ(cleared_state.design_count, 1);
  EXPECT_EQ(cleared_state.design_end_count, 1);
  EXPECT_TRUE(cleared_state.unused_counts.empty());
  EXPECT_TRUE(cleared_state.alt_unused_counts.empty());

  // Setting VersionCbk before SetUnusedCallbacks keeps VersionStrCbk null.
  DefParser::defrUnsetCallbacks();
  DefParser::defrSetVersionCbk(defVersionNumCallback);
  DefParser::defrSetUnusedCallbacks(defCustomUnusedCallback);
  EXPECT_EQ(DefParser::defContext.callbacks->VersionStrCbk, nullptr);
  EXPECT_EQ(DefParser::defContext.callbacks->VersionCbk, defVersionNumCallback);

  DefRecordedState version_state;
  f = openFile(def_path, "r");
  ASSERT_NE(f, nullptr);
  ASSERT_EQ(DefParser::defrRead(f.get(), def_path.c_str(), &version_state, 1),
            0);
  f.reset();

  EXPECT_EQ(version_state.version_num_count, 1);
  EXPECT_DOUBLE_EQ(version_state.version_num, 5.8);
  EXPECT_EQ(version_state.unused_counts[DefParser::defrVersionCbkType], 0);
  EXPECT_EQ(version_state.unused_counts[DefParser::defrVersionStrCbkType], 0);

  DefParser::defrClear();
}

TEST(LefDefUnusedCallbacks, DefStandaloneCallbacksInstance)
{
  const std::string def_path = writeTempFile("standalone.def", kMinimalDef);

  DefParser::defrClear();

  DefParser::defrCallbacks callbacks;
  DefParser::defrSettings settings;
  DefParser::defrSession session;
  DefRecordedState state;

  callbacks.DesignCbk = defDesignCallback;
  callbacks.SetUnusedCallbacks(defCustomUnusedCallback);

  DefParser::defrData def_data(&callbacks, &settings, &session);
  ScopedFile f = openFile(def_path, "r");
  ASSERT_NE(f, nullptr);
  def_data.File = f.get();
  def_data.session->FileName = const_cast<char*>(def_path.c_str());
  def_data.session->UserData = &state;
  def_data.session->reader_case_sensitive = 1;
  def_data.names_case_sensitive = 1;
  def_data.NeedPathData = 1;
  def_data.PathObj.Init();

  const int status = DefParser::defyyparse(&def_data);
  f.reset();

  EXPECT_EQ(status, 0);
  EXPECT_EQ(state.design_count, 1);
  EXPECT_EQ(state.version_str, "5.8");
  EXPECT_EQ(state.unused_counts[DefParser::defrUnitsCbkType], 1);
  EXPECT_EQ(state.unused_counts[DefParser::defrRowCbkType], 1);
  EXPECT_EQ(state.unused_counts[DefParser::defrComponentCbkType], 1);
  EXPECT_EQ(state.unused_counts[DefParser::defrPathCbkType], 1);
  EXPECT_EQ(state.unused_counts[DefParser::defrDesignEndCbkType], 1);
}

}  // namespace
}  // namespace odb
