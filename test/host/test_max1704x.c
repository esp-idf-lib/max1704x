/*
 * Host unit tests for max1704x_set_config() / max1704x_get_config().
 *
 * The I2C bus is replaced by a mock MAX1704X: 16-bit registers stored
 * big-endian, written and read as whole words as the datasheet requires
 * (MAX17048/MAX17049 datasheet, "Register Summary" and Table 2, CONFIG 0x0C
 * POR value 0x971C).
 *
 * Build and run: make -C test/host
 */

#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "max1704x.h"

#define REG_CONFIG 0x0C

static uint8_t regs[256][2];
static int writes;
static uint8_t last_write_reg;
static uint8_t last_write[2];
static int failures;

esp_err_t i2c_dev_create_mutex(i2c_dev_t *dev)
{
    (void)dev;
    return ESP_OK;
}

esp_err_t i2c_dev_delete_mutex(i2c_dev_t *dev)
{
    (void)dev;
    return ESP_OK;
}

esp_err_t i2c_dev_take_mutex(i2c_dev_t *dev)
{
    (void)dev;
    return ESP_OK;
}

esp_err_t i2c_dev_give_mutex(i2c_dev_t *dev)
{
    (void)dev;
    return ESP_OK;
}

esp_err_t i2c_dev_read_reg(const i2c_dev_t *dev, uint8_t reg, void *in_data, size_t in_size)
{
    (void)dev;
    if (in_size != 2)
        return ESP_FAIL;
    memcpy(in_data, regs[reg], 2);
    return ESP_OK;
}

esp_err_t i2c_dev_write_reg(const i2c_dev_t *dev, uint8_t reg, const void *out_data, size_t out_size)
{
    (void)dev;
    if (out_size != 2)
        return ESP_FAIL;
    memcpy(regs[reg], out_data, 2);
    memcpy(last_write, out_data, 2);
    last_write_reg = reg;
    writes++;
    return ESP_OK;
}

#define EXPECT(cond) do { \
        if (!(cond)) { \
            printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            failures++; \
        } \
    } while (0)

/* Leave a known non-zero pattern on the stack so that a local variable the
 * driver forgets to initialise shows up as 0xA5 instead of a lucky value. */
static void __attribute__((noinline)) dirty_stack(void)
{
    volatile uint8_t junk[512];
    for (size_t i = 0; i < sizeof(junk); i++)
        junk[i] = 0xA5;
}

static void reset_chip(uint8_t rcomp, uint8_t config_lsb)
{
    memset(regs, 0, sizeof(regs));
    regs[REG_CONFIG][0] = rcomp;
    regs[REG_CONFIG][1] = config_lsb;
    writes = 0;
    last_write_reg = 0;
    memset(last_write, 0, sizeof(last_write));
}

/* rcomp == 0 means "do not change RCOMP": the RCOMP byte the chip holds must
 * be written back, not an uninitialised stack byte. */
static void test_set_config_keeps_rcomp_when_zero(void)
{
    max1704x_t dev = { 0 };
    max1704x_config_t config = { 0 };

    dev.model = MAX17048_9;
    reset_chip(0x5A, 0x1C); /* custom RCOMP, ATHD 4 % */
    config.soc_change_alert = true;
    config.empty_alert_thresh = 10;

    dirty_stack();
    EXPECT(max1704x_set_config(&dev, &config) == ESP_OK);
    EXPECT(writes == 1);
    EXPECT(last_write_reg == REG_CONFIG);
    EXPECT(last_write[0] == 0x5A);
    EXPECT(last_write[1] == (0x40 | (32 - 10))); /* ALSC | ATHD */

    EXPECT(max1704x_get_config(&dev) == ESP_OK);
    EXPECT(dev.config.rcomp == 0x5A);
}

static void test_set_config_writes_given_rcomp(void)
{
    max1704x_t dev = { 0 };
    max1704x_config_t config = { 0 };

    dev.model = MAX17048_9;
    reset_chip(0x97, 0x1C);
    config.rcomp = 0x40;
    config.sleep_mode = true;
    config.empty_alert_thresh = 4;

    EXPECT(max1704x_set_config(&dev, &config) == ESP_OK);
    EXPECT(last_write[0] == 0x40);
    EXPECT(last_write[1] == (0x80 | 0x1C)); /* SLEEP | ATHD 4 % */
    EXPECT(dev.config.rcomp == 0x40);
}

/* dev->config.empty_alert_thresh is in percent (see max1704x_get_config());
 * set_config must cache the percent, not the raw ATHD field. */
static void test_set_config_caches_threshold_in_percent(void)
{
    max1704x_t dev = { 0 };
    max1704x_config_t config = { 0 };

    dev.model = MAX17048_9;
    reset_chip(0x97, 0x1C);
    config.empty_alert_thresh = 10;

    EXPECT(max1704x_set_config(&dev, &config) == ESP_OK);
    EXPECT(dev.config.empty_alert_thresh == 10);

    EXPECT(max1704x_get_config(&dev) == ESP_OK);
    EXPECT(dev.config.empty_alert_thresh == 10);
}

/* ATHD is 5 bits, 1 % to 32 % (datasheet, CONFIG register). 32 - 0 = 0x20
 * would land on the ALRT bit and leave ATHD at 0 (32 %). */
static void test_set_config_rejects_out_of_range_threshold(void)
{
    max1704x_t dev = { 0 };
    max1704x_config_t config = { 0 };

    dev.model = MAX17048_9;
    reset_chip(0x97, 0x1C);

    config.empty_alert_thresh = 0;
    EXPECT(max1704x_set_config(&dev, &config) == ESP_ERR_INVALID_ARG);
    config.empty_alert_thresh = 33;
    EXPECT(max1704x_set_config(&dev, &config) == ESP_ERR_INVALID_ARG);
    EXPECT(writes == 0);
    EXPECT(regs[REG_CONFIG][0] == 0x97 && regs[REG_CONFIG][1] == 0x1C);

    config.empty_alert_thresh = 1;
    EXPECT(max1704x_set_config(&dev, &config) == ESP_OK);
    EXPECT(last_write[1] == 0x1F);
    config.empty_alert_thresh = 32;
    EXPECT(max1704x_set_config(&dev, &config) == ESP_OK);
    EXPECT(last_write[1] == 0x00);
}

int main(void)
{
    test_set_config_keeps_rcomp_when_zero();
    test_set_config_writes_given_rcomp();
    test_set_config_caches_threshold_in_percent();
    test_set_config_rejects_out_of_range_threshold();

    if (failures)
    {
        printf("%d check(s) failed\n", failures);
        return 1;
    }
    printf("all max1704x host tests passed\n");
    return 0;
}
