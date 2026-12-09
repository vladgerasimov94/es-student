#include "api/api-commands.h"
#include "api/api.h"

#include <ctype.h>
#include <errno.h>
#include <inttypes.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include "block-task/block-task.h"
#include "button-task/button-task.h"
#include "device/device.h"
#include "firmware.h"
#include "led-task/led-task.h"
#include "pi-task/pi-task.h"
#include "platform/platform.h"
#include "profiling/profiling.h"
#include "systime/systime.h"

#define PI_DEFAULT_TERMS 1000000u
#define TELEMETRY_DEFAULT_PERIOD_MS 100

static bool parse_u32(const char *text, uint32_t *value)
{
    if (!isdigit((unsigned char)text[0]))
    {
        return false;
    }

    char *end;
    errno = 0;
    unsigned long number = strtoul(text, &end, 10);

    if (*end != '\0' || errno == ERANGE || number > UINT32_MAX)
    {
        return false;
    }

    *value = (uint32_t)number;
    return true;
}

static void cmd_pi_start(const command_t *command)
{
    uint32_t terms = PI_DEFAULT_TERMS;
    if (command->argc > 1 ||
        (command->argc == 1 && !parse_u32(command->argv[0], &terms)))
    {
        printf("error: usage pi_start [<terms>]\n");
        return;
    }

    if (terms == 0)
    {
        printf("error: terms must be greater than 0\n");
        return;
    }

    if (!pi_task_start(terms))
    {
        printf("error: pi is busy\n");
        return;
    }

    printf("pi: started, %" PRIu32 " terms\n", terms);
}

static void cmd_pi(const command_t *command)
{
    (void)command;
    double pi;
    uint64_t spent_us;
    if (pi_task_get_result(&pi, &spent_us))
    {
        printf("pi: %.9f in %" PRIu64 " ms\n", pi, spent_us / 1000);
    }
    else if (pi_task_get_state() == PI_STATE_RUNNING)
    {
        printf("pi: running\n");
    }
    else
    {
        printf("pi: not started\n");
    }
}

static void cmd_info(const command_t *command)
{
    (void)command;
    device_info_t info;
    device_get_info(&info);

    printf("name: %s\n", FIRMWARE_NAME);
    printf("version: %s\n", FIRMWARE_VERSION);
    printf("project: %s\n", FIRMWARE_PROJECT);
    printf("repo: %s\n", FIRMWARE_REPO);
    printf("board: %s\n", info.board);
    printf("serial: %s\n", info.serial);
    printf("chip: manufacturer 0x%03x, part 0x%04x, revision %u\n",
           (unsigned)info.manufacturer, (unsigned)info.part, (unsigned)info.revision);
    printf("pico-sdk: %s\n", info.sdk_version);
}

static void cmd_uptime(const command_t *command)
{
    (void)command;
    printf("uptime: %" PRIu64 " ms\n", systime_ms());
}

static void print_led_state(void)
{
    static const char *const state_names[] = {
        [LED_STATE_OFF] = "off",
        [LED_STATE_ON] = "on",
        [LED_STATE_BLINK] = "blink",
    };

    printf("led: %s, period %" PRIu32 " ms\n",
           state_names[led_task_get_state()], led_task_get_period_ms());
}

static void cmd_led_enable(const command_t *command)
{
    (void)command;
    led_task_set_state(LED_STATE_ON);
    print_led_state();
}

static void cmd_led_disable(const command_t *command)
{
    (void)command;
    led_task_set_state(LED_STATE_OFF);
    print_led_state();
}

static void cmd_led_blink(const command_t *command)
{
    (void)command;
    led_task_set_state(LED_STATE_BLINK);
    print_led_state();
}

static void cmd_led_period(const command_t *command)
{
    uint32_t period_ms;

    if (command->argc != 1 || !parse_u32(command->argv[0], &period_ms))
    {
        printf("error: usage led_period <period_ms>\n");
        return;
    }

    // годится ли такой период, решает задача светодиода
    if (!led_task_set_period_ms(period_ms))
    {
        printf("error: period_ms must be greater than 0\n");
        return;
    }

    // ответ: состояние и период светодиода
    print_led_state();
}

static void cmd_button(const command_t *command)
{
    (void)command;
    printf("button: %s, presses %" PRIu32 "\n",
           button_task_is_pressed() ? "pressed" : "released",
           button_task_get_press_count());
}

// напряжение на GP26 у platform, ответ voltage: <напряжение> V
static void cmd_get_voltage(const command_t *command)
{
    (void)command;
    if (platform_adc_busy())
    {
        printf("error: adc busy\n");
        return;
    }
    printf("voltage: %.3f V\n", platform_voltage_read());
}

// температура у platform, ответ temp: <температура> C
static void cmd_get_temp(const command_t *command)
{
    (void)command;
    if (platform_adc_busy())
    {
        printf("error: adc busy\n");
        return;
    }
    printf("temp: %.1f C\n", platform_temp_read());
}

static void cmd_charge_on(const command_t *command)
{
    (void)command;
    platform_charge_set(true);
    printf("charge: on\n");
}

static void cmd_charge_off(const command_t *command)
{
    (void)command;
    platform_charge_set(false);
    printf("charge: off\n");
}

void api_print_telemetry(const telemetry_record_t *record)
{
    printf("tm: %llu %.3f %.1f\n", (unsigned long long)record->time_us,
           record->voltage_v, record->temp_c);
}

static void cmd_tm_start(const command_t *command)
{
    if (platform_adc_busy())
    {
        printf("error: adc busy\n");
        return;
    }
    uint32_t period_ms = TELEMETRY_DEFAULT_PERIOD_MS;
    if (command->argc > 1 ||
        (command->argc == 1 && !parse_u32(command->argv[0], &period_ms)))
    {
        printf("error: usage tm_start [<period_ms>]\n");
        return;
    }

    if (!telemetry_task_start(period_ms))
    {
        printf("error: period_ms must be at least 10\n");
        return;
    }

    printf("telemetry: started, period %" PRIu32 " ms\n",
           telemetry_task_get_period_ms());
}

static void cmd_tm_stop(const command_t *command)
{
    (void)command;
    telemetry_task_stop();
    printf("telemetry: stopped\n");
}

static void cmd_timer_blink_start(const command_t *command)
{
    uint32_t period_ms;
    if (command->argc != 1 || !parse_u32(command->argv[0], &period_ms))
    {
        printf("error: usage timer_blink_start <period_ms>\n");
        return;
    }

    if (!platform_blink_start(period_ms))
    {
        printf("error: period_ms must be 10..60000\n");
        return;
    }

    led_task_set_state(LED_STATE_OFF);
    printf("timer_blink: started, period %" PRIu32 " ms\n", period_ms);
}

static void cmd_timer_blink_stop(const command_t *command)
{
    (void)command;
    printf("timer_blink: stopped, %" PRIu32 " toggles\n", platform_blink_stop());
}

static void cmd_cap_start(const command_t *command)
{
    uint32_t count, period_us;
    if (command->argc != 2 || !parse_u32(command->argv[0], &count) ||
        !parse_u32(command->argv[1], &period_us))
    {
        printf("error: usage cap_start <N> <period_us>\n");
        return;
    }

    if (count == 0 || count > PLATFORM_CAPTURE_MAX || period_us < 10)
    {
        printf("error: N must be 1..2000, period_us at least 10\n");
        return;
    }

    if (telemetry_task_get_state() == TELEMETRY_STATE_RUN ||
        !platform_capture_start(count, period_us))
    {
        printf("error: adc busy\n");
        return;
    }

    printf("capture: started, %" PRIu32 " samples, period %" PRIu32 " us\n",
           count, period_us);
}

static void cmd_cap_dump(const command_t *command)
{
    (void)command;
    if (!platform_capture_done())
    {
        printf("error: no capture\n");
        return;
    }

    platform_capture_t capture;
    platform_capture_get(&capture);
    printf("capture: %" PRIu32 " samples, period %" PRIu32
           " us, interval %" PRIu32 "..%" PRIu32 " us, handler %.1f %%\n",
           capture.count, capture.period_us, capture.min_interval_us,
           capture.max_interval_us, capture.handler_percent);
    for (uint32_t i = 0; i < capture.count; i++)
    {
        if (i % 16 == 0)
        {
            printf("cap:");
        }
        printf(" %u", (unsigned)capture.samples[i]);
        if (i % 16 == 15 || i + 1 == capture.count)
        {
            printf("\n");
        }
    }
}

static void print_dma_cap(const uint16_t *samples, uint32_t count, uint32_t time_us)
{
    uint16_t min_sample = samples[0];
    uint16_t max_sample = samples[0];
    uint32_t sum = 0;
    for (uint32_t i = 0; i < count; i++)
    {
        if (samples[i] < min_sample)
        {
            min_sample = samples[i];
        }
        if (samples[i] > max_sample)
        {
            max_sample = samples[i];
        }
        sum += samples[i];
    }

    uint64_t expected_us = (uint64_t)count * 1000000 / PLATFORM_SAMPLE_RATE_HZ;
    printf("dma_cap: %" PRIu32 " samples in %" PRIu32 " us, expected %" PRIu64
           " us, min %u max %u mean %.1f\n",
           count, time_us, expected_us, (unsigned)min_sample, (unsigned)max_sample,
           (double)sum / count);
}

static void start_block(uint32_t count, block_task_callback_t callback)
{
    if (telemetry_task_get_state() == TELEMETRY_STATE_RUN ||
        !block_task_start(count, callback))
    {
        printf("error: adc busy\n");
    }
}

static void cmd_dma_cap(const command_t *command)
{
    uint32_t count;
    if (command->argc != 1 || !parse_u32(command->argv[0], &count))
    {
        printf("error: usage dma_cap <N>\n");
        return;
    }

    if (count == 0 || count > PLATFORM_BLOCK_MAX)
    {
        printf("error: N must be 1..8192\n");
        return;
    }

    start_block(count, print_dma_cap);
}

// среднее и отклонение от среднего в кодах АЦП: среднеквадратичное и наибольшее
static void block_stats(const uint16_t *samples, uint32_t count, float *mean, float *rms, float *peak)
{
    uint32_t sum = 0;
    for (uint32_t i = 0; i < count; i++)
    {
        sum += samples[i];
    }
    int32_t center = (int32_t)(sum / count);

    // в целых числах: в float на 8192 отсчётах ядро считало бы в 24 раза дольше
    uint64_t squares = 0;
    uint32_t largest = 0;
    for (uint32_t i = 0; i < count; i++)
    {
        int32_t deviation = (int32_t)samples[i] - center;
        uint32_t size = deviation < 0 ? -deviation : deviation;
        squares += (uint64_t)(deviation * deviation);
        if (size > largest)
        {
            largest = size;
        }
    }

    *mean = (float)sum / count;
    *rms = sqrtf((float)squares / count);
    *peak = (float)largest;
}

// окно mic_level по умолчанию и окно mic_bias
#define MIC_DEFAULT_WINDOW_MS 100

static void print_mic_bias(const uint16_t *samples, uint32_t count, uint32_t time_us)
{
    (void)time_us;
    float mean, rms, peak;
    block_stats(samples, count, &mean, &rms, &peak);
    printf("mic: bias %.3f V\n", platform_adc_volts(mean));
}

static void print_mic_level(const uint16_t *samples, uint32_t count, uint32_t time_us)
{
    (void)time_us;
    float mean, rms, peak;
    block_stats(samples, count, &mean, &rms, &peak);
    uint32_t window_ms = count * 1000 / PLATFORM_SAMPLE_RATE_HZ;
    printf("mic: level %.1f mV rms, peak %.1f mV, %" PRIu32 " ms\n",
           platform_adc_volts(rms) * 1000, platform_adc_volts(peak) * 1000, window_ms);
}

static void cmd_mic_bias(const command_t *command)
{
    (void)command;
    start_block(PLATFORM_SAMPLE_RATE_HZ * MIC_DEFAULT_WINDOW_MS / 1000, print_mic_bias);
}

static void cmd_mic_level(const command_t *command)
{
    uint32_t window_ms = MIC_DEFAULT_WINDOW_MS;
    if (command->argc > 1 ||
        (command->argc == 1 && !parse_u32(command->argv[0], &window_ms)))
    {
        printf("error: usage mic_level [<ms>]\n");
        return;
    }
    uint64_t count = (uint64_t)window_ms * PLATFORM_SAMPLE_RATE_HZ / 1000;
    if (count == 0 || count > PLATFORM_BLOCK_MAX)
    {
        printf("error: ms must be 1..185\n");
        return;
    }
    start_block((uint32_t)count, print_mic_level);
}

// период индикатора записи во время потока
#define STREAM_BLINK_PERIOD_MS 250

static void cmd_stream_start(const command_t *command)
{
    uint32_t bits = 16;
    if (command->argc > 1 ||
        (command->argc == 1 && !parse_u32(command->argv[0], &bits)) ||
        (bits != 8 && bits != 16))
    {
        printf("error: usage stream_start [8|16]\n");
        return;
    }
    if (telemetry_task_get_state() == TELEMETRY_STATE_RUN ||
        !stream_task_start((uint8_t)bits))
    {
        printf("error: adc busy\n");
        return;
    }
    printf("stream: started, 44100 Hz, %u bit\n", (unsigned)stream_task_get_bits());
    platform_blink_start(STREAM_BLINK_PERIOD_MS);
    led_task_set_state(LED_STATE_OFF);
}

static void cmd_stream_stop(const command_t *command)
{
    (void)command;
    if (stream_task_get_state() == STREAM_STATE_RUN)
    {
        stream_task_stop();
        platform_blink_stop();
    }
    printf("stream: stopped, %" PRIu32 " frames, %" PRIu32 " samples, %" PRIu32 " overruns\n",
           stream_task_get_frames(), stream_task_get_samples(), stream_task_get_overruns());
}

static void cmd_generate_tone(const command_t *command)
{
    uint32_t freq_hz;
    if (command->argc != 1 || !parse_u32(command->argv[0], &freq_hz))
    {
        printf("error: usage generate_tone <Hz>\n");
        return;
    }
    if (!platform_tone_set(freq_hz))
    {
        printf("error: Hz must be 0 or 20..20000\n");
        return;
    }
    if (freq_hz == 0)
    {
        printf("tone: off\n");
    }
    else
    {
        printf("tone: %" PRIu32 " Hz\n", freq_hz);
    }
}

static void cmd_hang(const command_t *command)
{
    printf("hang: superloop stopped\n");

    // суперцикл больше не идёт, прерывания приходят как прежде
    while (1)
    {
    }
}

static void cmd_wdt_enable(const command_t *command)
{
    uint32_t timeout_ms;
    if (command->argc != 1 || !parse_u32(command->argv[0], &timeout_ms))
    {
        printf("error: usage wdt_enable <timeout_ms>\n");
        return;
    }
    if (!platform_watchdog_enable(timeout_ms))
    {
        printf("error: timeout_ms must be 1..8388\n");
        return;
    }
    printf("wdt: enabled, timeout %" PRIu32 " ms\n", timeout_ms);
}

static void cmd_reset_reason(const command_t *command)
{
    (void)command;
    uint32_t restarts;
    bool watchdog = platform_watchdog_caused_reset(&restarts);
    printf("reset: %s, restarts %" PRIu32 "\n", watchdog ? "watchdog" : "other", restarts);
}

static void cmd_profiling(const command_t *command)
{
    (void)command;
#if PROFILING_ENABLED
    for (uint32_t id = 0; id < PROFILING_STOPWATCH_COUNT; id++)
    {
        profiling_result_t result;
        if (profiling_get(id, &result))
        {
            printf("%-10s count %-10" PRIu32 " mean %.2f us  max %" PRIu32 " us\n",
                   result.name, result.count, result.mean_us, result.max_us);
        }
    }
#else
    printf("profiling is disabled in this build\n");
#endif
}

static void cmd_profiling_reset(const command_t *command)
{
    (void)command;
    profiling_reset();
    printf("profiling reset\n");
}

const api_command_t api_commands[] = {
    { "info", "device passport", cmd_info },
    { "uptime", "time since reset", cmd_uptime },
    { "led_enable", "turn the LED on", cmd_led_enable },
    { "led_disable", "turn the LED off", cmd_led_disable },
    { "led_blink", "blink the LED", cmd_led_blink },
    { "led_period", "set blink period: led_period <period_ms>", cmd_led_period },
    { "button", "button state and press count", cmd_button },
    { "get_voltage", "voltage on GP26, ADC input 0", cmd_get_voltage },
    { "get_temp", "chip temperature, degrees Celsius", cmd_get_temp },
    { "charge_on", "charge the RC circuit", cmd_charge_on },
    { "charge_off", "discharge the RC circuit", cmd_charge_off },
    { "tm_start", "start telemetry: tm_start [<period_ms>]", cmd_tm_start },
    { "tm_stop", "stop telemetry", cmd_tm_stop },
    { "timer_blink_start", "blink led by timer: timer_blink_start <period_ms>", cmd_timer_blink_start },
    { "timer_blink_stop", "stop timer blink, number of toggles", cmd_timer_blink_stop },
    { "cap_start", "capture ADC samples: cap_start <N> <period_us>", cmd_cap_start },
    { "cap_dump", "capture samples, intervals and handler time", cmd_cap_dump },
    { "mic_bias", "microphone DC bias", cmd_mic_bias },
    { "mic_level", "microphone level: mic_level [<ms>]", cmd_mic_level },
    { "wdt_enable", "enable watchdog: wdt_enable <timeout_ms>", cmd_wdt_enable },
    { "hang", "stop the superloop until reset", cmd_hang },
    { "reset_reason", "last reset cause and consecutive watchdog resets", cmd_reset_reason },
    { "generate_tone", "PWM tone: generate_tone <Hz>, 0 to stop", cmd_generate_tone },
    { "stream_start", "start ADC stream: stream_start [8|16]", cmd_stream_start },
    { "stream_stop", "stop stream and report totals", cmd_stream_stop },
    { "dma_cap", "capture an ADC block through DMA: dma_cap <N>", cmd_dma_cap },
    { "pi_start", "start calculating pi: pi_start [<terms>]", cmd_pi_start },
    { "pi", "pi calculation result or state", cmd_pi },
    { "profiling", "stopwatch results", cmd_profiling },
    { "profiling_reset", "reset stopwatch results", cmd_profiling_reset },
};

const uint32_t api_command_count = sizeof(api_commands) / sizeof(api_commands[0]);
