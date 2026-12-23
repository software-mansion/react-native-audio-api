#include <audioapi/utils/Result.hpp>
#include <gtest/gtest.h>
#include <memory>
#include <string>
#include <utility>

using namespace audioapi;

namespace {

using StringResult = Result<std::string, std::string>;

StringResult success() {
  return Ok("value");
}

StringResult failure() {
  return Err("error");
}

} // namespace

TEST(ResultTest, CallbacksMayLeaveOutTheValue) {
  EXPECT_EQ(success().map([] { return 1; }).unwrap(), 1);
  EXPECT_EQ(success().and_then([] { return failure(); }).unwrap_err(), "error");
  EXPECT_EQ(failure().map_err([] { return 2; }).unwrap_err(), 2);
  EXPECT_EQ(failure().or_else([] { return success(); }).unwrap(), "value");
}

TEST(ResultTest, SkipsTheCallbackOfTheOtherState) {
  bool called = false;
  const auto touch = [&called] {
    called = true;
    return success();
  };
  EXPECT_EQ(failure().and_then(touch).unwrap_err(), "error");
  EXPECT_EQ(success().or_else(touch).unwrap(), "value");
  EXPECT_FALSE(called);
}

TEST(ResultTest, PrefixErrPrefixesOnlyAnError) {
  EXPECT_EQ(failure().prefix_err("Failed: ").unwrap_err(), "Failed: error");
  EXPECT_EQ(success().prefix_err("Failed: ").unwrap(), "value");
}

TEST(ResultTest, InspectErrSeesTheErrorAndPassesTheResultOn) {
  std::string seen;
  const auto note = [&seen](const std::string &error) {
    seen = error;
  };
  EXPECT_EQ(success().inspect_err(note).unwrap(), "value");
  EXPECT_EQ(seen, "");
  EXPECT_EQ(failure().inspect_err(note).unwrap_err(), "error");
  EXPECT_EQ(seen, "error");
}

TEST(ResultTest, MapOrElsePicksTheFunctionOfTheState) {
  const auto onOk = [](const std::string &value) {
    return "ok " + value;
  };
  const auto onErr = [](const std::string &error) {
    return "err " + error;
  };
  EXPECT_EQ(success().map_or_else(onOk, onErr), "ok value");
  EXPECT_EQ(failure().map_or_else(onOk, onErr), "err error");
}

TEST(ResultTest, UnwrapOrElseComputesTheValueFromAnError) {
  const auto recover = [](const std::string &error) {
    return "from " + error;
  };
  EXPECT_EQ(success().unwrap_or_else(recover), "value");
  EXPECT_EQ(failure().unwrap_or_else(recover), "from error");
  EXPECT_EQ(failure().unwrap_or_else([] { return "default"; }), "default");
}

TEST(ResultTest, UnwrapOrAndOrElseLeaveAnLvalueResultIntact) {
  const StringResult ok = success();
  const StringResult err = failure();
  const std::string fallback = "default";
  const auto recover = [](const std::string &error) {
    return "from " + error;
  };
  EXPECT_EQ(ok.unwrap_or(fallback), "value");
  EXPECT_EQ(err.unwrap_or(fallback), "default");
  EXPECT_EQ(success().unwrap_or("default"), "value");
  EXPECT_EQ(failure().unwrap_or("default"), "default");
  EXPECT_EQ(ok.unwrap_or_else(recover), "value");
  EXPECT_EQ(err.unwrap_or_else(recover), "from error");
  EXPECT_EQ(ok.unwrap(), "value");
  EXPECT_EQ(err.unwrap_err(), "error");
}

TEST(ResultTest, CarriesMoveOnlyValues) {
  Result<std::unique_ptr<int>, std::string> result = Ok(std::make_unique<int>(3));
  const int value = std::move(result)
                        .prefix_err("unused")
                        .inspect_err([] {})
                        .map([](std::unique_ptr<int> owned) { return *owned; })
                        .unwrap();
  EXPECT_EQ(value, 3);
}
