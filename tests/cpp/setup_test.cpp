// The settings file of `xeyes-track`.
#include "xeyes/setup.hpp"

#include <gtest/gtest.h>

#include <filesystem>
#include <fstream>
#include <string>

namespace xeyes {
namespace {

const std::string kCamera = std::string(XEYES_TESTS) + "/../cameras/example.toml";

struct Setup loaded(const std::string& text) {
  // One file a test: ctest runs each in its own process, side by side, and a shared one is rewritten under another's feet.
  const std::filesystem::path path =
      std::filesystem::path(testing::TempDir()) / ("xeyes_setup_test_" + std::string(testing::UnitTest::GetInstance()->current_test_info()->name()) + ".toml");
  std::ofstream(path) << text;
  return load_setup(path.string());
}

std::string why_not(const std::string& text) {
  try {
    loaded(text);
  } catch (const CameraError& e) {
    return e.what();
  }
  return "";
}

TEST(Setup, EachEyeHasTheSharedSettingsAndItsOwn) {
  const struct Setup setup = loaded("setup = 2\nnumber = 14\ncamera = \"" + kCamera +
                             "\"\nshrink = 2\np4_edge_mm = 0.2\nspeed_mm_per_ms = 1\n"
                             "[right]\np4_edge_mm = 0.3\npupil_mm = [2, 7.5]\np4_model = [1, 2, 3, 4, 5, 6]\n");
  EXPECT_EQ(setup.setup, 2);
  EXPECT_EQ(setup.number, 14U);
  const auto& [left, right] = setup.eyes;
  EXPECT_EQ(left.camera.name, load_camera(kCamera).name);
  EXPECT_EQ(left.find.shrink, 2);
  EXPECT_EQ(right.find.shrink, 2);
  EXPECT_FLOAT_EQ(static_cast<float>(left.judge.p4_edge_mm), 0.2F);
  EXPECT_FLOAT_EQ(static_cast<float>(right.judge.p4_edge_mm), 0.3F);
  EXPECT_FLOAT_EQ(static_cast<float>(right.judge.speed_mm_per_ms), 1);
  EXPECT_FLOAT_EQ(static_cast<float>(right.find.pupil_mm[1]), 7.5F);
  EXPECT_DOUBLE_EQ(right.find.p4_model[5], 6);
  EXPECT_DOUBLE_EQ(left.find.p4_model[5], Settings{}.p4_model[5]);
}

TEST(Setup, WhatIsLeftOutIsTheDefaultOrNotStated) {
  const struct Setup setup = loaded("[left]\ncamera = \"" + kCamera + "\"\n[right]\ncamera = \"" + kCamera + "\"\n");
  EXPECT_EQ(setup.setup, 0);
  EXPECT_EQ(setup.number, 0U);
  EXPECT_EQ(setup.eyes[0].find.shrink, Settings{}.shrink);
  EXPECT_FALSE(setup.barcode.line_bit || setup.barcode.inverted || setup.barcode.read_at);
}

TEST(Setup, SaysHowTheBarcodeLineIsRead) {
  const std::string camera = "camera = \"" + kCamera + "\"\n";
  const auto line = loaded(camera + "barcode_bit = 3\nbarcode_inverted = true\nbarcode_read_at_ns = 500\nbarcode_read_at_error_ns = 20").barcode;
  EXPECT_EQ(line.line_bit, 3);
  EXPECT_EQ(line.inverted, true);
  ASSERT_TRUE(line.read_at);
  EXPECT_EQ(line.read_at->ns, 500);
  EXPECT_EQ(line.read_at->error_ns, 20);
  EXPECT_NE(why_not(camera + "barcode_bit = \"one\"").find("barcode_bit is not a whole number"), std::string::npos);
  EXPECT_NE(why_not(camera + "barcode_inverted = 1").find("barcode_inverted is not true or false"), std::string::npos);
  EXPECT_NE(why_not(camera + "barcode_read_at_ns = 0.5\nbarcode_read_at_error_ns = 1").find("barcode_read_at_ns is not a whole number"), std::string::npos);
  for (const char* const half : {"barcode_read_at_ns = 0", "barcode_read_at_error_ns = 0"}) {
    EXPECT_NE(why_not(camera + half).find("go together"), std::string::npos) << half;
  }
  EXPECT_NE(why_not(camera + "barcode_read_at_ns = 0\nbarcode_read_at_error_ns = -1").find("less than 0"), std::string::npos);
  EXPECT_NE(why_not(camera + "[left]\nbarcode_bit = 1").find("barcode_bit"), std::string::npos) << "both cameras read one line";
}

TEST(Setup, SaysWhatIsGivenUpAsTheDriveFills) {
  const std::string camera = "camera = \"" + kCamera + "\"\n";
  EXPECT_EQ(loaded(camera).space, SpaceLimits{});
  const SpaceLimits all{.warn_hours = 2, .condense_minutes = 20.5, .patches_hours = 0, .rows_hours = 12, .condensed_part = 0.3, .look_s = 5};
  EXPECT_EQ(loaded("space_warn_hours = 2\nspace_condense_minutes = 20.5\nspace_patches_hours = 0\nspace_rows_hours = 12\nspace_condensed_part = 0.3\n"
                   "space_look_s = 5\n" + camera).space, all);
  EXPECT_NE(why_not(camera + "space_warn_hours = -1").find("space_warn_hours is not a number from 0 to 1000000"), std::string::npos);
  EXPECT_NE(why_not(camera + "space_warn_hours = nan").find("space_warn_hours is not a number"), std::string::npos);
  EXPECT_NE(why_not(camera + "space_rows_hours = \"8\"").find("space_rows_hours is not a number"), std::string::npos);
  EXPECT_NE(why_not(camera + "space_condensed_part = 1.5").find("more than all of it"), std::string::npos);
  EXPECT_NE(why_not(camera + "space_look_s = 0").find("never be looked at"), std::string::npos);
  EXPECT_NE(why_not(camera + "[left]\nspace_warn_hours = 1").find("space_warn_hours"), std::string::npos) << "both eyes fill one drive";
}

/// PI 2026-12-13: one image every 100 ms and 2 s in each minute, both settings.
TEST(Setup, SaysWhatCondensedVideoKeepsWhateverTheEyeDoes) {
  const std::string camera = "camera = \"" + kCamera + "\"\n";
  EXPECT_EQ(loaded(camera).condensed, (Setup::Condensed{.every_ms = 100, .audit_s = 2, .audit_every_s = 60}));
  EXPECT_EQ(loaded(camera + "condensed_every_ms = 50\ncondensed_audit_s = 1.5\ncondensed_audit_every_s = 30\n").condensed,
            (Setup::Condensed{.every_ms = 50, .audit_s = 1.5, .audit_every_s = 30}));
  EXPECT_EQ(loaded(camera + "condensed_every_ms = 0\ncondensed_audit_every_s = 0\ncondensed_audit_s = 5\n").condensed,
            (Setup::Condensed{.every_ms = 0, .audit_s = 5, .audit_every_s = 0})) << "none of either";
  EXPECT_NE(why_not(camera + "condensed_audit_s = 61").find("longer than condensed_audit_every_s"), std::string::npos);
  EXPECT_NE(why_not(camera + "condensed_every_ms = -1").find("condensed_every_ms is not a number"), std::string::npos);
}

TEST(Setup, SaysHowOftenTheLabClockIsToldOf) {
  const std::string camera = "camera = \"" + kCamera + "\"\n";
  EXPECT_EQ(loaded(camera).lab_clock_every_s, 60);
  EXPECT_EQ(loaded(camera + "lab_clock_every_s = 5").lab_clock_every_s, 5);
}

/// The lamp's warning (XY-072): its threshold and the band it holds within, the band 0.05 if left out. The band has the console's limits;
/// one that would keep the warning with P1 as bright as usual is narrowed to what is left of 1, and said, never refused.
TEST(Setup, SaysWhenTheLampIsTakenToBeDim) {
  const std::string camera = "camera = \"" + kCamera + "\"\n";
  EXPECT_EQ(loaded(camera).lamp_dim_part, 0.7);
  EXPECT_EQ(loaded(camera).lamp_dim_band, 0.05);
  EXPECT_TRUE(loaded(camera).notes.empty());
  EXPECT_EQ(loaded(camera + "lamp_dim_band = 0").lamp_dim_band, 0);
  EXPECT_EQ(loaded(camera + "lamp_dim_part = 0.6\nlamp_dim_band = 0.2").lamp_dim_band, 0.2);
  EXPECT_NE(why_not(camera + "lamp_dim_band = -0.1").find("lamp_dim_band is not a number from 0"), std::string::npos);
  EXPECT_NE(why_not(camera + "lamp_dim_band = 0.3").find("lamp_dim_band is 0 to 0.2, as on the console"), std::string::npos);
  for (const auto& [text, part] : {std::pair<std::string, double>{"lamp_dim_part = 0.9\nlamp_dim_band = 0.2", 0.9}, {"lamp_dim_part = 0.97", 0.97},
                                   {"lamp_dim_part = 1", 1.0}}) {
    const struct Setup narrowed = loaded(camera + text);
    EXPECT_EQ(narrowed.lamp_dim_part, part) << text;
    EXPECT_LE(narrowed.lamp_dim_part + narrowed.lamp_dim_band, 1) << text;
    EXPECT_NEAR(narrowed.lamp_dim_band, 1 - part, 1e-12) << text;
    ASSERT_EQ(narrowed.notes.size(), 1U) << text;
    EXPECT_NE(narrowed.notes[0].find("more than all of it together: the band is"), std::string::npos) << narrowed.notes[0];
  }
}

TEST(Setup, SaysTheOpticsAndTheLampAsAPersonWroteThem) {
  const std::string camera = "camera = \"" + kCamera + "\"\n";
  const struct Setup none = loaded(camera);
  EXPECT_FALSE(none.lamp || none.eyes[0].optics || none.eyes[1].optics || none.barcode.protocol);
  EXPECT_EQ(none.temperature_every_s, 60);
  const struct Setup setup = loaded(camera + "barcode_protocol = \"a frame\"\ntemperature_every_s = 30\n"
                                    "[left.optics]\nlens = \"a lens\"\nfocal_mm = 50\nmirrored = true\n"
                                    "[right.optics]\nf_number = 8.5\n[lamp]\nled = \"an LED\"\nnd_od = 0.5\n");
  EXPECT_EQ(setup.barcode.protocol, "a frame");
  EXPECT_EQ(setup.temperature_every_s, 30);
  EXPECT_EQ(*setup.eyes[0].optics, (Facts{{"focal_mm", 50.0}, {"lens", std::string("a lens")}, {"mirrored", true}}));
  EXPECT_EQ(*setup.eyes[1].optics, (Facts{{"f_number", 8.5}}));
  EXPECT_EQ(*setup.lamp, (Facts{{"led", std::string("an LED")}, {"nd_od", 0.5}}));
  EXPECT_NE(why_not(camera + "[left.optics]\nzoom = 2").find("unknown: left.optics.zoom"), std::string::npos);
  EXPECT_NE(why_not(camera + "[left.optics]\nlens = 2").find("left.optics.lens is not text"), std::string::npos);
  EXPECT_NE(why_not(camera + "[lamp]\nnd_od = \"half\"").find("lamp.nd_od is not a number"), std::string::npos);
  EXPECT_NE(why_not(camera + "[lamp]\nnd_od = nan").find("lamp.nd_od is not a number"), std::string::npos);
  EXPECT_NE(why_not(camera + "[right.optics]\nmirrored = 1").find("right.optics.mirrored is not true or false"), std::string::npos);
  EXPECT_NE(why_not(camera + "lamp = 1").find("lamp is not a table"), std::string::npos);
  EXPECT_NE(why_not(camera + "[left]\nlamp = 1").find("lamp"), std::string::npos) << "one lamp lights both eyes";
  EXPECT_NE(why_not(camera + "barcode_protocol = 3").find("barcode_protocol is not text"), std::string::npos);
}

TEST(Setup, ACameraIsBesideTheFile) {
  const auto beside = std::filesystem::path(testing::TempDir()) / "xeyes_beside.toml";
  std::filesystem::copy_file(kCamera, beside, std::filesystem::copy_options::overwrite_existing);
  EXPECT_EQ(loaded("camera = \"xeyes_beside.toml\"").eyes[1].camera.name, load_camera(kCamera).name);
}

TEST(Setup, NamesWhatItCannotUse) {
  const std::string camera = "camera = \"" + kCamera + "\"\n";
  EXPECT_NE(why_not("").find("missing: camera, for the left eye"), std::string::npos);
  EXPECT_NE(why_not("[left]\n" + camera).find("missing: camera, for the right eye"), std::string::npos);
  EXPECT_NE(why_not("camera = 3").find("camera is not text"), std::string::npos);
  EXPECT_NE(why_not("camera = \"nowhere.toml\"").find("nowhere.toml"), std::string::npos);
  EXPECT_NE(why_not(camera + "p4_edge = 1").find("unknown: p4_edge"), std::string::npos);
  EXPECT_NE(why_not(camera + "[right]\nnumber = 1").find("unknown: right.number"), std::string::npos);
  EXPECT_NE(why_not(camera + "left = 1").find("left is not a table"), std::string::npos);
  EXPECT_NE(why_not(camera + "shrink = 2.5").find("shrink: not a whole number"), std::string::npos);
  EXPECT_NE(why_not(camera + "shrink = \"4\"").find("shrink is not a number"), std::string::npos);
  EXPECT_NE(why_not(camera + "pupil_mm = [2]").find("pupil_mm takes 2 numbers, not 1"), std::string::npos);
  EXPECT_NE(why_not(camera + "[left]\npupil_mm = [2, \"b\"]").find("left.pupil_mm is not a number"), std::string::npos);
  EXPECT_NE(why_not(camera + "setup = 65536").find("setup is not a whole number from 0 to 65535"), std::string::npos);
  EXPECT_NE(why_not(camera + "number = -1").find("number is not a whole number"), std::string::npos);
  EXPECT_NE(why_not(camera + "number = 1.0").find("number is not a whole number"), std::string::npos);
  EXPECT_NE(why_not("a = \n").find("line 1"), std::string::npos);
}

}  // namespace
}  // namespace xeyes
