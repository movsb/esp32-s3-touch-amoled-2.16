/*
 * SPDX-FileCopyrightText: 2015-2024 Espressif Systems (Shanghai) CO LTD
 * SPDX-FileCopyrightText: 2025 Waveshare
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#include <stdio.h>
#include <string.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_system.h"
#include "esp_err.h"
#include "esp_log.h"
#include "esp_check.h"
#include "driver/gpio.h"
#include "esp_lcd_panel_io.h"
#include "esp_lcd_touch.h"
#include "esp_lcd_touch_cst9217.h"
#include "cst92xx_report.h"

static const char *TAG = "CST9217";

/* CST9217 registers */
#define ESP_LCD_TOUCH_CST9217_DATA_REG 0xD000
#define ESP_LCD_TOUCH_CST9217_PROJECT_ID_REG 0xD204
#define ESP_LCD_TOUCH_CST9217_CMD_MODE_REG   0xD101
#define ESP_LCD_TOUCH_CST9217_CHECKCODE_REG  0xD1FC
#define ESP_LCD_TOUCH_CST9217_RESOLUTION_REG 0xD1F8

/* CST9217 parameters */
#define CST9217_ACK_VALUE 0xAB
#define CST9217_MAX_TOUCH_POINTS CST92XX_MAX_POINTS
#define CST9217_DATA_LENGTH (CST9217_MAX_TOUCH_POINTS * 5 + 5)

/*******************************************************************************
 * Function definitions
 *******************************************************************************/
static esp_err_t esp_lcd_touch_cst9217_read_data(esp_lcd_touch_handle_t tp);
static bool esp_lcd_touch_cst9217_get_xy(esp_lcd_touch_handle_t tp, uint16_t *x, uint16_t *y, uint16_t *strength, uint8_t *point_num, uint8_t max_point_num);
static esp_err_t esp_lcd_touch_cst9217_del(esp_lcd_touch_handle_t tp);
static esp_err_t cst9217_get_track_id(esp_lcd_touch_handle_t tp, uint8_t *ids, uint8_t count);
static esp_err_t cst9217_read_reg(esp_lcd_touch_handle_t tp, uint16_t reg, uint8_t *data, size_t len);
static esp_err_t cst9217_write_reg(esp_lcd_touch_handle_t tp, uint16_t reg, uint8_t *data, size_t len);
static esp_err_t cst9217_reset(esp_lcd_touch_handle_t tp);
static esp_err_t cst9217_read_config(esp_lcd_touch_handle_t tp);

/*******************************************************************************
 * Public API functions
 *******************************************************************************/

esp_err_t esp_lcd_touch_new_i2c_cst9217(const esp_lcd_panel_io_handle_t io, const esp_lcd_touch_config_t *config, esp_lcd_touch_handle_t *out_touch)
{
	esp_err_t ret = ESP_OK;
	esp_lcd_touch_handle_t cst9217 = NULL;

	ESP_RETURN_ON_FALSE(io && config && out_touch, ESP_ERR_INVALID_ARG, TAG, "Invalid arguments");

	/* Allocate memory for controller */
	cst9217 = heap_caps_calloc(1, sizeof(esp_lcd_touch_t), MALLOC_CAP_DEFAULT);
	ESP_RETURN_ON_FALSE(cst9217, ESP_ERR_NO_MEM, TAG, "No memory for CST9217");

	/* Communication interface */
	cst9217->io = io;

	/* Set callbacks */
	cst9217->read_data = esp_lcd_touch_cst9217_read_data;
	cst9217->get_xy = esp_lcd_touch_cst9217_get_xy;
	cst9217->get_track_id = cst9217_get_track_id;
	cst9217->del = esp_lcd_touch_cst9217_del;

	/* Mutex init */
	cst9217->data.lock.owner = portMUX_FREE_VAL;

	/* Save config */
	memcpy(&cst9217->config, config, sizeof(esp_lcd_touch_config_t));

	if (cst9217->config.int_gpio_num != GPIO_NUM_NC) {
		const gpio_config_t int_gpio_config = {
			.mode = GPIO_MODE_INPUT,
			.intr_type = (cst9217->config.levels.interrupt ? GPIO_INTR_POSEDGE : GPIO_INTR_NEGEDGE),
			.pin_bit_mask = BIT64(cst9217->config.int_gpio_num)
		};
		ESP_GOTO_ON_ERROR(gpio_config(&int_gpio_config), err, TAG, "GPIO intr config failed");

		/* Register interrupt callback */
		if (cst9217->config.interrupt_callback) {
			esp_lcd_touch_register_interrupt_callback(cst9217, cst9217->config.interrupt_callback);
		}
	}

	/* Initialize reset GPIO */
	if (cst9217->config.rst_gpio_num != GPIO_NUM_NC)
	{
		gpio_config_t rst_gpio_cfg = {
			.pin_bit_mask = BIT64(cst9217->config.rst_gpio_num),
			.mode = GPIO_MODE_OUTPUT,
		};
		ESP_GOTO_ON_ERROR(gpio_config(&rst_gpio_cfg), err, TAG, "GPIO config failed");
	}

	/* Hardware reset */
	ESP_GOTO_ON_ERROR(cst9217_reset(cst9217), err, TAG, "Reset failed");

	/* Read chip configuration */
	ESP_GOTO_ON_ERROR(cst9217_read_config(cst9217), err, TAG, "Read config failed");

	*out_touch = cst9217;
	return ESP_OK;

err:
	if (cst9217)
	{
		esp_lcd_touch_cst9217_del(cst9217);
	}
	return ret;
}

/*******************************************************************************
 * Private functions
 *******************************************************************************/

static esp_err_t esp_lcd_touch_cst9217_read_data(esp_lcd_touch_handle_t tp)
{
	uint8_t data[CST9217_DATA_LENGTH] = {0};
	esp_err_t ret = ESP_OK;

	ESP_GOTO_ON_ERROR(
		cst9217_read_reg(tp, ESP_LCD_TOUCH_CST9217_DATA_REG, data, sizeof(data)),
		err, TAG, "Read data failed");

	// Acknowledge every successfully read report so the controller can send the next.
	uint8_t ack = CST9217_ACK_VALUE;
	ret = cst9217_write_reg(tp, ESP_LCD_TOUCH_CST9217_DATA_REG, &ack, 1);
	cst92xx_point_t points[CST92XX_MAX_POINTS];
	int count = cst92xx_decode(data, sizeof(data), points);
	portENTER_CRITICAL(&tp->data.lock);
	tp->data.points = 0;
	if (ret == ESP_OK && count > 0) {
		for (int i = 0; i < count && tp->data.points < CONFIG_ESP_LCD_TOUCH_MAX_POINTS; ++i) {
			if (points[i].x > tp->config.x_max || points[i].y > tp->config.y_max)
				continue;
			const int slot = tp->data.points++;
			tp->data.coords[slot].x = points[i].x;
			tp->data.coords[slot].y = points[i].y;
			tp->data.coords[slot].track_id = points[i].id;
		}
	}
	portEXIT_CRITICAL(&tp->data.lock);
	if (count < 0)
		return ESP_ERR_INVALID_RESPONSE;

	return ret;

err:
	portENTER_CRITICAL(&tp->data.lock);
	tp->data.points = 0;
	portEXIT_CRITICAL(&tp->data.lock);
	if (tp->config.rst_gpio_num != GPIO_NUM_NC) {
		gpio_set_level(tp->config.rst_gpio_num, 0);
		vTaskDelay(pdMS_TO_TICKS(10));
		gpio_set_level(tp->config.rst_gpio_num, 1);
		vTaskDelay(pdMS_TO_TICKS(50));
	}
	return ESP_FAIL;
}

static bool esp_lcd_touch_cst9217_get_xy(esp_lcd_touch_handle_t tp, uint16_t *x, uint16_t *y, uint16_t *strength, uint8_t *point_num, uint8_t max_point_num)
{
	assert(tp && x && y && point_num);

	portENTER_CRITICAL(&tp->data.lock);
	*point_num = (tp->data.points > max_point_num) ? max_point_num : tp->data.points;

	for (size_t i = 0; i < *point_num; i++)
	{
		x[i] = tp->data.coords[i].x;
		y[i] = tp->data.coords[i].y;
		if (strength)
			strength[i] = 1; /* Strength not supported */
	}

	portEXIT_CRITICAL(&tp->data.lock);
	return (*point_num > 0);
}

static esp_err_t esp_lcd_touch_cst9217_del(esp_lcd_touch_handle_t tp)
{
	if (tp->config.rst_gpio_num != GPIO_NUM_NC)
	{
		gpio_reset_pin(tp->config.rst_gpio_num);
	}
	if (tp->config.int_gpio_num != GPIO_NUM_NC)
	{
		gpio_reset_pin(tp->config.int_gpio_num);
	}
	free(tp);
	return ESP_OK;
}

static esp_err_t cst9217_reset(esp_lcd_touch_handle_t tp)
{
	if (tp->config.rst_gpio_num != GPIO_NUM_NC) {
		ESP_RETURN_ON_ERROR(gpio_set_level(tp->config.rst_gpio_num, 0), TAG, "Reset low failed");
		vTaskDelay(pdMS_TO_TICKS(10));
		ESP_RETURN_ON_ERROR(gpio_set_level(tp->config.rst_gpio_num, 1), TAG, "Reset high failed");
		vTaskDelay(pdMS_TO_TICKS(50));
	}
	return ESP_OK;
}

static esp_err_t cst9217_read_config(esp_lcd_touch_handle_t tp)
{
	uint8_t data[4] = {0};
	esp_err_t ret = ESP_OK;

	ESP_RETURN_ON_ERROR(
		cst9217_write_reg(tp, ESP_LCD_TOUCH_CST9217_CMD_MODE_REG, NULL, 0),
		TAG, "Enter command mode failed");
	vTaskDelay(pdMS_TO_TICKS(10));

	ESP_RETURN_ON_ERROR(
		cst9217_read_reg(tp, ESP_LCD_TOUCH_CST9217_CHECKCODE_REG, data, 4),
		TAG, "Read checkcode failed");
	ESP_LOGI(TAG, "Checkcode: 0x%02X%02X%02X%02X",
		   data[0], data[1], data[2], data[3]);

	ESP_RETURN_ON_ERROR(
		cst9217_read_reg(tp, ESP_LCD_TOUCH_CST9217_RESOLUTION_REG, data, 4),
		TAG, "Read resolution failed");
	uint16_t res_x = (data[1] << 8) | data[0];
	uint16_t res_y = (data[3] << 8) | data[2];
	ESP_LOGI(TAG, "Resolution X: %d, Y: %d", res_x, res_y);

	ESP_RETURN_ON_ERROR(
		cst9217_read_reg(tp, ESP_LCD_TOUCH_CST9217_PROJECT_ID_REG, data, 4),
		TAG, "Read project ID failed");
	uint16_t chipType = (data[3] << 8) | data[2];
	uint32_t projectID = (data[1] << 8) | data[0];
	ESP_LOGI(TAG, "Chip Type: 0x%04X, ProjectID: 0x%04lX", chipType, projectID);
	ret = cst9217_write_reg(tp, 0xD109, NULL, 0);
	vTaskDelay(pdMS_TO_TICKS(10));
	return ret;
}

static esp_err_t cst9217_read_reg(esp_lcd_touch_handle_t tp, uint16_t reg, uint8_t *data, size_t len)
{
	uint8_t reg_buf[2] = {reg >> 8, reg & 0xFF};
	const int max_retries = 5;
	esp_err_t ret;

	for (int retry = 0; retry < max_retries; retry++) {
		ret = esp_lcd_panel_io_tx_param(tp->io, reg_buf[0], &reg_buf[1], 1);
		if (ret != ESP_OK) {
			ESP_LOGD(TAG, "TX failed, retry %d", retry);
			vTaskDelay(pdMS_TO_TICKS(3));
			continue;
		}

		vTaskDelay(pdMS_TO_TICKS(2));

		ret = esp_lcd_panel_io_rx_param(tp->io, -1, data, len);
		if (ret == ESP_OK) {
			return ESP_OK;
		}
		ESP_LOGD(TAG, "RX failed, retry %d", retry);
		vTaskDelay(pdMS_TO_TICKS(3));
	}

	if (tp->config.rst_gpio_num != GPIO_NUM_NC) {
		ESP_LOGW(TAG, "Trigger hardware reset");
		gpio_set_level(tp->config.rst_gpio_num, 0);
		vTaskDelay(pdMS_TO_TICKS(10));
		gpio_set_level(tp->config.rst_gpio_num, 1);
		vTaskDelay(pdMS_TO_TICKS(100));
	}
	return ESP_FAIL;
}

static esp_err_t cst9217_get_track_id(esp_lcd_touch_handle_t tp, uint8_t *ids, uint8_t count)
{
	portENTER_CRITICAL(&tp->data.lock);
	for (int i = 0; i < count && i < tp->data.points; ++i)
		ids[i] = tp->data.coords[i].track_id;
	portEXIT_CRITICAL(&tp->data.lock);
	return ESP_OK;
}

static esp_err_t cst9217_write_reg(esp_lcd_touch_handle_t tp, uint16_t reg, uint8_t *data, size_t len)
{
	if (len > 8)
		return ESP_ERR_INVALID_ARG;
	uint8_t payload[9] = {reg & 0xff};
	if (len)
		memcpy(payload + 1, data, len);
	return esp_lcd_panel_io_tx_param(tp->io, reg >> 8, payload, len + 1);
}
