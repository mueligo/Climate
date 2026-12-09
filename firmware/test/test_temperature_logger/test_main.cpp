#include <unity.h>

#include <cmath>

#include "temperature_logger.h"
#include "reliability_tests.h"

void setUp() {}
void tearDown() {}

void test_classifies_invalid_temperature()
{
    TEST_ASSERT_EQUAL(TemperatureStatus::kInvalid,
                      classifyTemperature(NAN, 18.0F, 30.0F));
}

void test_classifies_low_temperature()
{
    TEST_ASSERT_EQUAL(TemperatureStatus::kLow,
                      classifyTemperature(17.9F, 18.0F, 30.0F));
}

void test_classifies_normal_temperature_at_thresholds()
{
    TEST_ASSERT_EQUAL(TemperatureStatus::kNormal,
                      classifyTemperature(18.0F, 18.0F, 30.0F));
    TEST_ASSERT_EQUAL(TemperatureStatus::kNormal,
                      classifyTemperature(30.0F, 18.0F, 30.0F));
}

void test_classifies_high_temperature()
{
    TEST_ASSERT_EQUAL(TemperatureStatus::kHigh,
                      classifyTemperature(30.1F, 18.0F, 30.0F));
}

void test_median_of_three_rejects_single_outlier()
{
    TEST_ASSERT_FLOAT_WITHIN(0.001F, 25.1F, medianOfThree(25.1F, 80.0F, 24.9F));
}

void test_ema_moves_toward_measurement()
{
    TEST_ASSERT_FLOAT_WITHIN(0.001F, 26.0F, exponentialMovingAverage(25.0F, 30.0F, 0.2F));
}

void test_alarm_hysteresis_holds_high_until_clear_threshold()
{
    TEST_ASSERT_EQUAL(TemperatureStatus::kHigh,
                      classifyTemperatureWithHysteresis(29.5F, TemperatureStatus::kHigh,
                                                        18.0F, 30.0F, 1.0F));
    TEST_ASSERT_EQUAL(TemperatureStatus::kNormal,
                      classifyTemperatureWithHysteresis(29.0F, TemperatureStatus::kHigh,
                                                        18.0F, 30.0F, 1.0F));
}

void test_alarm_debouncer_requires_two_consecutive_samples()
{
    AlarmDebouncer debouncer(2);
    TEST_ASSERT_EQUAL(TemperatureStatus::kNormal, debouncer.update(TemperatureStatus::kHigh));
    TEST_ASSERT_EQUAL(TemperatureStatus::kHigh, debouncer.update(TemperatureStatus::kHigh));
}

int main(int argc, char **argv)
{
    if (argc == 2 && !strcmp(argv[1], "--emit-fixture")) {
        char payload[reliability::kPayloadSize];
        if (!exampleSerializedReading(payload, sizeof(payload))) return 1;
        puts(payload); return 0;
    }
    UNITY_BEGIN();
    RUN_TEST(test_classifies_invalid_temperature);
    RUN_TEST(test_classifies_low_temperature);
    RUN_TEST(test_classifies_normal_temperature_at_thresholds);
    RUN_TEST(test_classifies_high_temperature);
    RUN_TEST(test_median_of_three_rejects_single_outlier);
    RUN_TEST(test_ema_moves_toward_measurement);
    RUN_TEST(test_alarm_hysteresis_holds_high_until_clear_threshold);
    RUN_TEST(test_alarm_debouncer_requires_two_consecutive_samples);
    RUN_TEST(test_invalid_interrupts_debounce_and_filter_history);
    RUN_TEST(test_complete_filter_pipeline_and_plausibility);
    RUN_TEST(test_persistent_queue_replays_immutable_identity);
    RUN_TEST(test_queue_full_does_not_overwrite_and_wraps_after_ack);
    RUN_TEST(test_torn_append_is_counted_and_recovery_retains_good_records);
    RUN_TEST(test_write_reached_flash_but_failed_return_does_not_reuse_ordinal);
    RUN_TEST(test_torn_ack_falls_back_and_never_reclaims_uncheckpointed_slot);
    RUN_TEST(test_crc_detects_payload_identity_and_length_corruption);
    RUN_TEST(test_backoff_caps_and_identity_rollover_is_explicit);
    RUN_TEST(test_config_bounds_and_url_restrictions);
    RUN_TEST(test_ack_requires_typed_complete_acceptance);
    RUN_TEST(test_delivery_is_request_only_and_survives_uptime_wrap);
    RUN_TEST(test_config_json_rejects_coercion_missing_and_fractional_fields);
    RUN_TEST(test_actual_reading_serialization_is_immutable_and_bounded);
    RUN_TEST(test_ack_rejects_trailing_documents_garbage_and_embedded_nul);
    RUN_TEST(test_boot_probation_waits_beyond_watchdog_and_confirms_recent_progress);
    RUN_TEST(test_boot_probation_rejects_started_then_stalled_or_missing_task);
    return UNITY_END();
}
