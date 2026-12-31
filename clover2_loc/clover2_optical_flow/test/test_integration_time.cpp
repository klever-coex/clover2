// clover2
#include <clover2_optical_flow/detail/integration_time.hpp>

// gtest
#include <gtest/gtest.h>

// STL
#include <cstdint>
#include <limits>

namespace clover2_optical_flow::detail {
namespace {

TEST(integration_time, checks_duration_before_rounding_to_microseconds) {
    const auto duration = rclcpp::Duration::from_nanoseconds;

    EXPECT_FALSE(integration_time_us(std::nullopt, 0.1));
    EXPECT_FALSE(integration_time_us(duration(-1000), 0.1));
    EXPECT_FALSE(integration_time_us(duration(0), 0.1));
    EXPECT_FALSE(integration_time_us(duration(499), 0.1));
    EXPECT_EQ(integration_time_us(duration(500), 0.1), 1U);
    EXPECT_EQ(integration_time_us(duration(100000000), 0.1), 100000U);
    EXPECT_FALSE(integration_time_us(duration(100000001), 0.1));
    EXPECT_FALSE(integration_time_us(duration(1000),
                                     std::numeric_limits<double>::quiet_NaN()));
}

TEST(integration_time, rejects_overflow_after_rounding) {
    constexpr auto max_us = std::numeric_limits<std::uint32_t>::max();
    constexpr auto max_ns = static_cast<std::int64_t>(max_us) * 1000;
    const auto duration = rclcpp::Duration::from_nanoseconds;

    EXPECT_EQ(integration_time_us(duration(max_ns + 499), 5000.0), max_us);
    EXPECT_FALSE(integration_time_us(duration(max_ns + 500), 5000.0));
}

}  // namespace
}  // namespace clover2_optical_flow::detail
